// Drill list port handling and Wii controller support (src/shared/game/pad_map.h,
// src/menu/game/training.cpp, src/menu/mode_select.cpp, src/menu/setup_browser.cpp):
// - controllingPort() follows gmSetRule+0x24 across all 8 ports (GC 0-3, Wii
//   4-7), falls back to the first connected pad, and requires Wii ports to
//   report a valid Wii controller type (1-3);
// - any connected GC or Wii pad may open, operate, take over, close and reopen
//   the list and recordings browser using its controller-type button map;
// - inputs are hidden while open and held close buttons stay hidden until
//   released without masking other buttons.
#include <gf/gf_pad_status.h>
#include <gf/gf_scene.h>
#include <gm/gm_global.h>
#include <string.h>

#include "host/canvas.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/gfx/draw.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/ui/style.h"
#include "menu/mode_select.h"
#include "menu/bests_file.h"
#include "menu/game/select.h"
#include "menu/game/training.h"
#include "menu/quick_setup.h"
#include "menu/session.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/per_char_bests.h"
#include "shared/version.h"

using namespace tm;

namespace {
    enum {
        kButtonB = 0x200,
        kButtonA = 0x100,
        kButtonX = 0x400,
        kDpadDown = 0x4
    };

#if defined(TM_NIGHTLY) && TM_NIGHTLY
    enum {
        kAllModesCharTrainingRow = 20,
        kAllModesQuickSetupRow = 21,
        kAllModesSavedSetupsRow = 22,
        kAllModesCreditsRow = 23,
        kTechArcadeCharTrainingRow = 7,
        kTechArcadeBttRow = 8,
        kTechArcadeLastRow = 8
    };
#else
    enum {
        kAllModesQuickSetupRow = 20,
        kAllModesSavedSetupsRow = 21,
        kAllModesCreditsRow = 22,
        kTechArcadeBttRow = 7,
        kTechArcadeLastRow = 7
    };
#endif

    void initPads(gfPadStatus pads[iface::kPadCount], u32 connectedMask,
                  u32 wiiType = static_cast<u32>(gfPadType::WIIMOTE))
    {
        menu::attachSession(host::fakes::block());
        memset(pads, 0, sizeof(gfPadStatus) * iface::kPadCount);
        for (int i = 0; i < iface::kPadCount; i++)
        {
            bool on = (connectedMask & (1u << i)) != 0;
            u32 type = i < 4 ? static_cast<u32>(gfPadType::GCC) : wiiType;
            pads[i].m_error = static_cast<s8>(on ? gfPadError::NONE : gfPadError::NO_CONTROLLER);
            pads[i].m_controllerType = static_cast<gfPadType::PadType>(type);
            host::fakes::setPadConnected(i, on);
            host::fakes::setPadType(i, type);
        }
    }

    void setPadType(gfPadStatus pads[iface::kPadCount], int port, u32 type)
    {
        pads[port].m_controllerType = static_cast<gfPadType::PadType>(type);
        host::fakes::setPadType(port, type);
    }

    void setPadInput(gfPadStatus& p, u32 buttons, s8 stickX = 0, s8 stickY = 0)
    {
        p.m_buttonsCurrentFrame.bits = buttons;
        p.m_buttonsCurrentFrame2.bits = buttons;
        p.m_buttonsHeld.bits = buttons;
        p.m_buttonsPressedThisFrame.bits = buttons;
        p.m_buttonsPressedThisFrame2.bits = buttons;
        p.m_stickX = stickX;
        p.m_stickY = stickY;
    }

    void stepFrame(gfPadStatus pads[iface::kPadCount])
    {
        menu::modeSelect::onPads(iface::kPadsSystem, pads);
    }

    void tapDown(gfPadStatus pads[iface::kPadCount], int port, int count, u32 downBtn = kDpadDown)
    {
        for (int i = 0; i < count; i++)
        {
            setPadInput(pads[port], downBtn);
            stepFrame(pads);
            setPadInput(pads[port], 0);
            stepFrame(pads);
        }
    }

    void seedRecordingAndStartPath()
    {
        static const struct {
            u32 addr;
            u32 val;
        } kStartPath[] = {
            {0x806F1550u, 0x3BC00001u}, {0x806F1554u, 0x39C00007u}, {0x806F167Cu, 0x80110284u},
            {0x806F1680u, 0x2C000002u}, {0x806F16C0u, 0x93CF0008u}, {0x806F16C4u, 0x7DE37B78u},
            {0x806F16C8u, 0x91CF000Cu}, {0x806F16CCu, 0x9ACF0010u}, {0x806F16D0u, 0x48000279u},
            {0x807038C4u, 0x806F1628u}, {0x807038CCu, 0x806F167Cu}
        };
        for (u32 i = 0; i < sizeof(kStartPath) / sizeof(kStartPath[0]); i++)
        {
            host::mem::setWord(kStartPath[i].addr, kStartPath[i].val);
        }
        host::mem::setWord(0x80002810u, 0); // My Music flag off

        u8 rec[storage::kRecordingMinBytes];
        memset(rec, 0, sizeof(rec));
        storage::FileHeader* hdr = reinterpret_cast<storage::FileHeader*>(rec);
        hdr->magic = storage::kRecordingMagic;
        hdr->format = storage::kRecordingFormat;
        hdr->headerSize = sizeof(storage::FileHeader);
        hdr->size = storage::kRecordingMinBytes;
        reinterpret_cast<storage::RecordingHead*>(rec + storage::kRecordingListBytes)->placements =
            storage::kRecordingHeadBytes;
        storage::RecordingInfo* info = reinterpret_cast<storage::RecordingInfo*>(rec + sizeof(storage::FileHeader));
        strcpy(info->name, "260102-030405");
        info->hmnKind = 0x00;
        info->hmnIcon = 0x00;
        info->cpuKind = 0x07;
        info->cpuIcon = 0x07;
        info->stage = 0x02;
        hdr->checksum = storage::checksum(rec + storage::kChecksumFrom, hdr->size - storage::kChecksumFrom);
        host::card::put("260102-030405.tmr", rec, sizeof(rec));
    }
}

TEST(drill_list, controlling_port_supports_gc_and_wii_ports)
{
    gfPadStatus pads[iface::kPadCount];

    // Wii ports 4..7 return themselves when connected, even if GC port 0 is connected.
    initPads(pads, (1u << 0) | 0xF0u, gfPadType::WII_CLASSIC);
    for (u32 wii = 4; wii < 8; wii++)
    {
        host::fakes::setMenuPort(wii);
        CHECK_EQ(static_cast<int>(wii), menu::training::controllingPort());
    }

    // No GC pad connected (menu port defaulted to 0): falls back to connected Wii port 4.
    initPads(pads, 1u << 4, gfPadType::WIIMOTE);
    host::fakes::setMenuPort(0);
    CHECK_EQ(4, menu::training::controllingPort());

    // Wii port with unidentified controllerType == 0 is treated as disconnected (0x806894D0).
    initPads(pads, 1u << 4, gfPadType::GCC);
    host::fakes::setMenuPort(4);
    CHECK_EQ(-1, menu::training::controllingPort());

    // No pad connected on any port 0..7: returns -1.
    initPads(pads, 0u);
    host::fakes::setMenuPort(0);
    CHECK_EQ(-1, menu::training::controllingPort());

    // Port 1 unplugged, port 3 (index 2) connected: falls back to port 3.
    initPads(pads, 1u << 2);
    host::fakes::setMenuPort(0);
    CHECK_EQ(2, menu::training::controllingPort());

    // Port 2 controlling and connected: returns port 2 (index 1).
    initPads(pads, (1u << 0) | (1u << 1));
    host::fakes::setMenuPort(1);
    CHECK_EQ(1, menu::training::controllingPort());
}

TEST(drill_list, wii_controlling_port_auto_opens_and_hides_wii_pad)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 4, gfPadType::WIIMOTE); // sideways Wii Remote 1 only
    host::fakes::setMenuPort(4);
    menu::modeSelect::attach();

    CHECK(host::log::contains("drills: list opened (auto) for port 5"));

    setPadInput(pads[4], game::kPadA | game::kPadWii2 | game::kPadDDown, 60, -70);
    stepFrame(pads);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame2.bits);
    CHECK_EQ(0, static_cast<int>(pads[4].m_stickX));
    CHECK_EQ(0, static_cast<int>(pads[4].m_stickY));
    menu::modeSelect::detach();
}

TEST(drill_list, no_connected_pad_does_not_auto_open_or_blank_pads)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 0u); // no GC or Wii pad connected
    host::fakes::setMenuPort(0);
    menu::modeSelect::attach();

    CHECK(!host::log::contains("drills: list opened"));
    CHECK(host::log::contains("no controlling pad"));
    setPadInput(pads[5], kButtonA, 40, 50);
    stepFrame(pads);
    CHECK_EQ(static_cast<u32>(kButtonA), pads[5].m_buttonsCurrentFrame.bits);
    CHECK_EQ(40, static_cast<int>(pads[5].m_stickX));
    menu::modeSelect::detach();
}

TEST(drill_list, drill_done_with_wii_port_auto_opens)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 4, gfPadType::NUNCHUK);
    host::fakes::setMenuPort(4);
    menu::session().drill = 1;
    menu::session().drillRan = 1;
    menu::modeSelect::attach();

    CHECK(host::log::contains("drills: list opened (auto) for port 5"));
    CHECK_EQ(0, static_cast<int>(menu::session().drill));
    CHECK_EQ(0, static_cast<int>(menu::session().drillRan));
    setPadInput(pads[4], game::kPadA | game::kPadWiiA);
    stepFrame(pads);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    menu::modeSelect::detach();
}

TEST(drill_list, any_connected_gcc_operates_list_when_port1_unplugged_and_wii_pad_hidden_while_open)
{
    gfPadStatus pads[iface::kPadCount];
    // Start with port 1, port 2, port 3, port 4 and Wii port 4 connected; menu on port 1.
    initPads(pads, 0x1Fu, gfPadType::WIIMOTE);
    host::fakes::setMenuPort(0);
    menu::modeSelect::attach();
    CHECK(host::log::contains("drills: list opened (auto) for port 1"));

    // Frame 1: GC ports neutral clears wait-release; Wii pad 4 is hidden while open.
    setPadInput(pads[4], game::kPadA | game::kPadWii2 | game::kPadDDown, 50, -50);
    stepFrame(pads);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    CHECK_EQ(0, static_cast<int>(pads[4].m_stickX));
    setPadInput(pads[4], 0);

    // Unplug port 1; port 2's first press claims ownership without acting on row 0.
    pads[0].m_error = gfPadError::NO_CONTROLLER;
    setPadInput(pads[1], kButtonB);
    stepFrame(pads);
    CHECK_EQ(0u, pads[1].m_buttonsCurrentFrame.bits); // GC pad hidden while list is open
    CHECK(!host::log::contains("drills: list closed"));

    // Port 2 goes neutral, switches to Scenarios (R), then moves down to row 1 (Techchase).
    setPadInput(pads[1], 0);
    stepFrame(pads);
    setPadInput(pads[1], game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Scenarios"));
    setPadInput(pads[1], 0);
    stepFrame(pads);
    setPadInput(pads[1], kDpadDown);
    stepFrame(pads);
    CHECK(host::log::contains("drills: row 1 "));

    // Port 2 goes neutral (idle); port 3 claims ownership without acting, then moves back up to row 0.
    setPadInput(pads[1], 0);
    setPadInput(pads[2], game::kPadDUp);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: row 0 "));
    setPadInput(pads[2], 0);
    stepFrame(pads);
    setPadInput(pads[2], game::kPadDUp);
    stepFrame(pads);
    CHECK(host::log::contains("drills: row 0 "));

    // Port 3 goes neutral (idle); port 4 claims ownership without closing, then closes with tap B.
    setPadInput(pads[2], 0);
    setPadInput(pads[3], kButtonB);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: list closed"));
    setPadInput(pads[3], 0);
    stepFrame(pads);
    setPadInput(pads[3], kButtonB);
    stepFrame(pads);
    setPadInput(pads[3], 0);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list closed (B)"));

    // Once closed, Wii pad 4 inputs pass through to the character select untouched.
    setPadInput(pads[3], 0);
    setPadInput(pads[4], game::kPadA | game::kPadWii2, 0, 0);
    stepFrame(pads);
    CHECK_EQ(static_cast<u32>(game::kPadA | game::kPadWii2), pads[4].m_buttonsCurrentFrame.bits);
    menu::modeSelect::detach();
}

TEST(drill_list, active_owner_cannot_be_stolen_by_another_port)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 0x0Fu);
    host::fakes::setMenuPort(0);
    menu::modeSelect::attach();
    CHECK(host::log::contains("drills: list opened (auto) for port 1"));

    // Neutral frame to clear wait-release on all ports, then switch to Scenarios.
    stepFrame(pads);
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Scenarios"));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Port 1 holds Down (active); port 2 presses B and must NOT steal or close the list.
    setPadInput(pads[0], kDpadDown);
    setPadInput(pads[1], kButtonB);
    stepFrame(pads);
    CHECK(host::log::contains("drills: row 1 "));
    CHECK(!host::log::contains("drills: list closed"));
    CHECK(!host::log::contains("drills: list handed to port 2"));

    // Port 2 goes neutral while port 1 is still active, then presses B again: still refused.
    setPadInput(pads[0], kDpadDown);
    setPadInput(pads[1], 0);
    stepFrame(pads);
    setPadInput(pads[0], kDpadDown);
    setPadInput(pads[1], kButtonB);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: list closed"));
    CHECK(!host::log::contains("drills: list handed to port 2"));

    // Port 1 returns to neutral (idle), port 2 returns to neutral, then port 2 takes over and closes.
    setPadInput(pads[0], 0);
    setPadInput(pads[1], 0);
    stepFrame(pads);
    setPadInput(pads[1], kButtonB);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list handed to port 2"));
    CHECK(!host::log::contains("drills: list closed"));
    setPadInput(pads[1], 0);
    stepFrame(pads);
    setPadInput(pads[1], kButtonB);
    stepFrame(pads);
    setPadInput(pads[1], 0);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list closed (B)"));
    menu::modeSelect::detach();
}

TEST(drill_list, browser_load_uses_new_owner_port_after_takeover)
{
    // Seed sqTraining::setNext words checked by training::startMatch() and a
    // minimal valid recording on the fake SD card.
    static const struct {
        u32 addr;
        u32 val;
    } kStartPath[] = {
        {0x806F1550u, 0x3BC00001u}, {0x806F1554u, 0x39C00007u}, {0x806F167Cu, 0x80110284u},
        {0x806F1680u, 0x2C000002u}, {0x806F16C0u, 0x93CF0008u}, {0x806F16C4u, 0x7DE37B78u},
        {0x806F16C8u, 0x91CF000Cu}, {0x806F16CCu, 0x9ACF0010u}, {0x806F16D0u, 0x48000279u},
        {0x807038C4u, 0x806F1628u}, {0x807038CCu, 0x806F167Cu}
    };
    for (u32 i = 0; i < sizeof(kStartPath) / sizeof(kStartPath[0]); i++)
    {
        host::mem::setWord(kStartPath[i].addr, kStartPath[i].val);
    }
    host::mem::setWord(0x80002810u, 0); // My Music flag off

    // (The smallest recording the browser accepts: both headers and two placements.)
    u8 rec[storage::kRecordingMinBytes];
    memset(rec, 0, sizeof(rec));
    storage::FileHeader* hdr = reinterpret_cast<storage::FileHeader*>(rec);
    hdr->magic = storage::kRecordingMagic;
    hdr->format = storage::kRecordingFormat;
    hdr->headerSize = sizeof(storage::FileHeader);
    hdr->size = storage::kRecordingMinBytes;
    reinterpret_cast<storage::RecordingHead*>(rec + storage::kRecordingListBytes)->placements =
        storage::kRecordingHeadBytes;
    storage::RecordingInfo* info = reinterpret_cast<storage::RecordingInfo*>(rec + sizeof(storage::FileHeader));
    strcpy(info->name, "260102-030405");
    info->hmnKind = 0x00;
    info->hmnIcon = 0x00;
    info->cpuKind = 0x07;
    info->cpuIcon = 0x07;
    info->stage = 0x02;
    hdr->checksum = storage::checksum(rec + storage::kChecksumFrom, hdr->size - storage::kChecksumFrom);
    host::card::put("260102-030405.tmr", rec, sizeof(rec));

    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 0x03u); // ports 1 and 2 connected
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads); // neutral frame clears wait-release

    // Port 1 opens Saved Lab Setups via All Modes utility row (X shortcut removed).
    setPadInput(pads[0], kButtonX);
    stepFrame(pads);
    CHECK(!host::log::contains("browser: opened"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    tapDown(pads, 0, kAllModesSavedSetupsRow);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK(host::log::contains("browser: opened for port 1"));
    setPadInput(pads[0], 0);
    for (int i = 0; i < 4; i++)
    {
        menu::modeSelect::onRender(0);
        stepFrame(pads);
    }

    // Unplug port 1 while the browser is open; port 2 takes over and loads the recording.
    pads[0].m_error = gfPadError::NO_CONTROLLER;
    setPadInput(pads[1], kButtonA); // takeover press: claims ownership without acting
    stepFrame(pads);
    CHECK(host::log::contains("drills: list handed to port 2"));
    CHECK(!host::log::contains("browser: starting"));

    setPadInput(pads[1], 0); // neutral clears wait-release
    stepFrame(pads);
    setPadInput(pads[1], kButtonA); // port 2 loads the recording
    stepFrame(pads);
    setPadInput(pads[1], 0);
    for (int i = 0; i < 4; i++)
    {
        menu::modeSelect::onRender(0);
        stepFrame(pads);
    }

    CHECK(host::log::contains("browser: starting 260102-030405.tmr"));
    // gmPlayerInitData+7 is controller (port + 1): port 2 must be 2, not stale port 1 (1).
    CHECK_EQ(2, static_cast<int>(g_GameGlobal->m_selCharData->raw[0xB8 + 7]));
    menu::modeSelect::detach();
}

TEST(drill_list, pad_map_buttons_and_reopen)
{
    const game::PadMap& gcc = game::padMap(gfPadType::GCC);
    const game::PadMap& cls = game::padMap(gfPadType::WII_CLASSIC);
    const game::PadMap& wii = game::padMap(gfPadType::WIIMOTE);
    const game::PadMap& nun = game::padMap(gfPadType::NUNCHUK);

    CHECK(strcmp(gcc.reopenHint, "L+R = Training Menu") == 0);
    CHECK(strcmp(cls.reopenHint, "L+R = Training Menu") == 0);
    CHECK(strcmp(wii.reopenHint, "- + B = Training Menu") == 0);
    CHECK(strcmp(nun.reopenHint, "C+Z = Training Menu") == 0);

    // Sideways B trigger sets 0x400040 (including kPadL 0x40) and must not match pagePrev.
    CHECK_EQ(0u, wii.pagePrev & game::kPadL);
    CHECK_EQ(0u, wii.pagePrev & game::kPadWiiB);

    // Classic ZL/ZR map to pagePrev/pageNext without colliding on shared kPadZ (0x10).
    CHECK((cls.pagePrev & game::kPadClassicZL) != 0);
    CHECK((cls.pageNext & game::kPadClassicZR) != 0);
    CHECK_EQ(0u, cls.pagePrev & game::kPadZ);
    CHECK_EQ(0u, cls.pageNext & game::kPadZ);

    // Reopen combos require both buttons held, a fresh edge on at least one, and !D-Down.
    CHECK(game::reopenPressed(gcc, game::kPadL | game::kPadR, game::kPadR));
    CHECK(!game::reopenPressed(gcc, game::kPadL | game::kPadR | game::kPadDDown, game::kPadR));
    CHECK(!game::reopenPressed(gcc, game::kPadL | game::kPadR, 0));
    CHECK(!game::reopenPressed(gcc, game::kPadL, game::kPadL));
    CHECK(!game::reopenPressed(wii, game::kPadWiiMinus, game::kPadWiiMinus));
    CHECK(!game::reopenPressed(wii, game::kPadWiiB | game::kPadL, game::kPadWiiB | game::kPadL));
    CHECK(game::reopenPressed(wii, game::kPadWiiMinus | game::kPadWiiB | game::kPadL, game::kPadWiiB | game::kPadL));
    CHECK(!game::reopenPressed(wii, game::kPadWiiMinus | game::kPadWiiB | game::kPadL | game::kPadDDown,
                               game::kPadWiiB | game::kPadL));
    CHECK(!game::reopenPressed(wii, game::kPadWiiMinus | game::kPadWiiB | game::kPadL, 0));
    CHECK(game::reopenPressed(nun, game::kPadX | game::kPadNunchukC | game::kPadZ, game::kPadZ));
    CHECK(!game::reopenPressed(nun, game::kPadX | game::kPadNunchukC | game::kPadZ | game::kPadDDown, game::kPadZ));
    CHECK(!game::reopenPressed(nun, game::kPadX | game::kPadNunchukC, game::kPadX | game::kPadNunchukC));
}

TEST(drill_list, sideways_and_nunchuk_actions_reopen_and_selective_hiding)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 4, gfPadType::WIIMOTE);
    host::fakes::setMenuPort(4);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    CHECK(host::log::contains("drills: list opened (auto) for port 5"));
    stepFrame(pads); // neutral clears wait-release

    // Sideways B trigger (0x400040) must not close or act on the list.
    setPadInput(pads[4], game::kPadL | game::kPadWiiB);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: list closed"));
    CHECK(!host::log::contains("drills: exiting to Solo"));
    setPadInput(pads[4], 0);
    stepFrame(pads);

    // Sideways 2 (0x20100) selects Training Lab, closes to CSS, and hides both bits of 2
    // until released without hiding another button (1 = 0x10200) pressed after closing.
    setPadInput(pads[4], game::kPadA | game::kPadWii2);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list closed (Training Lab)"));
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);

    // While 2 is still held and 1 is newly pressed (and CSS back gate is closed): 2 stays hidden, 1 passes through.
    setPadInput(pads[4], game::kPadA | game::kPadWii2 | game::kPadB | game::kPadWii1);
    stepFrame(pads);
    CHECK_EQ(static_cast<u32>(game::kPadB | game::kPadWii1), pads[4].m_buttonsCurrentFrame.bits);

    // Releasing 2 clears its mask; pressing - alone neither opens the list nor
    // hides - from the game (P+ reads - for special fighters at match start).
    setPadInput(pads[4], 0);
    stepFrame(pads);
    setPadInput(pads[4], game::kPadWiiMinus);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: list opened (- + B)"));
    CHECK_EQ(static_cast<u32>(game::kPadWiiMinus), pads[4].m_buttonsCurrentFrame.bits);

    // Holding - then pressing B opens the list and hides B on that frame so CSS
    // does not step the costume backward.
    setPadInput(pads[4], game::kPadWiiMinus | game::kPadWiiB | game::kPadL);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list opened (- + B) for port 5"));
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);

    // Hot-swap to Nunchuk while a button is held: wait-release resets so no phantom action fires.
    setPadType(pads, 4, gfPadType::NUNCHUK);
    setPadInput(pads[4], game::kPadA | game::kPadWiiA);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: exiting to Solo"));
    setPadInput(pads[4], 0);
    stepFrame(pads);

    // Nunchuk A selects the highlighted row with stick held up (stays on row 0 Training Lab);
    // stick stays hidden until neutral.
    host::log::clear();
    setPadInput(pads[4], game::kPadA | game::kPadWiiA, 0, 80);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list closed (Training Lab)"));
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    CHECK_EQ(0, static_cast<int>(pads[4].m_stickY));
    setPadInput(pads[4], 0, 0, 80);
    stepFrame(pads);
    CHECK_EQ(0, static_cast<int>(pads[4].m_stickY));
    setPadInput(pads[4], 0, 0, 0);
    stepFrame(pads);
    setPadInput(pads[4], 0, 0, 80);
    stepFrame(pads);
    CHECK_EQ(80, static_cast<int>(pads[4].m_stickY));

    // Nunchuk C alone does not reopen; C+Z reopens and hides both buttons.
    setPadInput(pads[4], game::kPadX | game::kPadNunchukC);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: list opened (C+Z)"));
    setPadInput(pads[4], game::kPadX | game::kPadNunchukC | game::kPadZ);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list opened (C+Z) for port 5"));
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    menu::modeSelect::detach();
}

TEST(drill_list, reopen_hint_prefers_gc_then_present_wii_type)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 4, gfPadType::WIIMOTE);
    host::fakes::setMenuPort(4);
    menu::modeSelect::attach();
    stepFrame(pads);
    CHECK(strcmp(menu::modeSelect::reopenHint(), "- + B = Training Menu") == 0);

    // Switching the sole Wii pad to Nunchuk updates the hint to C+Z.
    setPadType(pads, 4, gfPadType::NUNCHUK);
    stepFrame(pads);
    CHECK(strcmp(menu::modeSelect::reopenHint(), "C+Z = Training Menu") == 0);

    // Classic Controller alone reports L+R.
    setPadType(pads, 4, gfPadType::WII_CLASSIC);
    stepFrame(pads);
    CHECK(strcmp(menu::modeSelect::reopenHint(), "L+R = Training Menu") == 0);

    // Active owner is Wii port 4 (sideways): plugging an idle GC pad keeps the owner's hint.
    setPadType(pads, 4, gfPadType::WIIMOTE);
    pads[0].m_error = gfPadError::NONE;
    host::fakes::setPadConnected(0, true);
    stepFrame(pads);
    CHECK(strcmp(menu::modeSelect::reopenHint(), "- + B = Training Menu") == 0);

    // Once GC port 0 takes ownership (e.g. via nav or menu port transfer), hint reflects GC.
    setPadInput(pads[0], game::kPadDDown);
    stepFrame(pads);
    CHECK(strcmp(menu::modeSelect::reopenHint(), "L+R = Training Menu") == 0);

    // Unplug GC pad: back to sideways hint.
    setPadInput(pads[0], 0u);
    pads[0].m_error = gfPadError::NO_CONTROLLER;
    host::fakes::setPadConnected(0, false);
    stepFrame(pads);
    CHECK(strcmp(menu::modeSelect::reopenHint(), "- + B = Training Menu") == 0);
    menu::modeSelect::detach();
}

TEST(drill_list, wii_browser_load_writes_wii_controller_slot)
{
    seedRecordingAndStartPath();

    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 4, gfPadType::WIIMOTE); // sideways Wii Remote on port 5 (index 4)
    host::fakes::setMenuPort(4);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads); // neutral clears wait-release

    // Sideways navigates down to All Modes Saved Lab Setups row and presses 2 (confirm).
    setPadInput(pads[4], game::kPadWiiA);
    stepFrame(pads);
    CHECK(!host::log::contains("browser: opened"));
    setPadInput(pads[4], 0);
    stepFrame(pads);
    tapDown(pads, 4, kAllModesSavedSetupsRow, game::kPadDDown);
    setPadInput(pads[4], game::kPadA | game::kPadWii2);
    stepFrame(pads);
    CHECK(host::log::contains("browser: opened for port 5"));
    setPadInput(pads[4], 0);
    for (int i = 0; i < 4; i++)
    {
        menu::modeSelect::onRender(0);
        stepFrame(pads);
    }

    // Sideways 2 (0x20100) loads the recording for port 5.
    setPadInput(pads[4], game::kPadA | game::kPadWii2);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    for (int i = 0; i < 4; i++)
    {
        menu::modeSelect::onRender(0);
        stepFrame(pads);
    }

    CHECK(host::log::contains("browser: starting 260102-030405.tmr"));
    // gmPlayerInitData+7 is controller (port + 1): port 5 (index 4) must be 5.
    CHECK_EQ(5, static_cast<int>(g_GameGlobal->m_selCharData->raw[0xB8 + 7]));
    menu::modeSelect::detach();
}

namespace {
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
}

TEST(drill_list, draw_pending_shows_css_mode_pill_and_reopen_works)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 4, gfPadType::NUNCHUK);
    host::fakes::setMenuPort(4);
    host::fakes::setTrainingSelectRunning(true);
    menu::session().labChosen = 1; // list stays closed so onRender runs drawPending()
    menu::modeSelect::attach();
    stepFrame(pads);

    // Brawl-styled CSS mode pill shows active mode + controller-appropriate reopen badge.
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(host::canvas::runs() >= 3);
    CHECK(host::canvas::rects() >= 4);
    CHECK(canvasDrew("TRAINING LAB"));
    CHECK(canvasDrew("C+Z"));
    CHECK(canvasDrew("Modes"));
    CHECK(strcmp(menu::modeSelect::reopenHint(), "C+Z = Training Menu") == 0);

    setPadType(pads, 4, gfPadType::WIIMOTE);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("TRAINING LAB"));
    CHECK(canvasDrew("- + B"));
    CHECK(canvasDrew("Modes"));
    CHECK(strcmp(menu::modeSelect::reopenHint(), "- + B = Training Menu") == 0);

    setPadType(pads, 4, gfPadType::WII_CLASSIC);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("L+R"));
    CHECK(canvasDrew("Modes"));
    CHECK(strcmp(menu::modeSelect::reopenHint(), "L+R = Training Menu") == 0);

    pads[0].m_error = gfPadError::NONE;
    host::fakes::setPadConnected(0, true);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("L+R"));
    CHECK(canvasDrew("Modes"));
    CHECK(strcmp(menu::modeSelect::reopenHint(), "L+R = Training Menu") == 0);

    // Armed tech practice shows its own name in the CSS mode pill.
    menu::session().drill = drills::kDrillWavedash;
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("WAVEDASH"));
    menu::session().drill = drills::kDrillNone;

    // L+R+D-Down must NOT reopen (never collides with P+ Code Menu).
    setPadInput(pads[0], game::kPadL | game::kPadR | game::kPadDDown);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: list opened (L+R)"));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Reopen combo (GC L+R) still opens the menu cleanly.
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list opened (L+R) for port 1"));
    menu::modeSelect::detach();
}

TEST(drill_list, unidentified_wii_port_does_not_auto_open_or_blank)
{
    gfPadStatus pads[iface::kPadCount];
    // Wii port 4 with m_error == NONE but m_controllerType == 0 (unidentified).
    initPads(pads, 1u << 4, gfPadType::GCC);
    host::fakes::setMenuPort(4);
    menu::modeSelect::attach();

    CHECK(!host::log::contains("drills: list opened"));
    CHECK(host::log::contains("no controlling pad"));

    setPadInput(pads[4], game::kPadA | game::kPadDDown, 60, -70);
    stepFrame(pads);
    CHECK_EQ(static_cast<u32>(game::kPadA | game::kPadDDown), pads[4].m_buttonsCurrentFrame.bits);
    CHECK_EQ(60, static_cast<int>(pads[4].m_stickX));
    CHECK_EQ(-70, static_cast<int>(pads[4].m_stickY));
    menu::modeSelect::detach();
}

TEST(drill_list, wii_disconnect_clears_release_mask_and_stick_wait)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 4, gfPadType::NUNCHUK);
    host::fakes::setMenuPort(4);
    menu::modeSelect::attach();
    stepFrame(pads); // neutral clears wait-release

    // Close the list with A held and stick tilted (up stays on row 0 Training Lab):
    // both stay hidden until released.
    setPadInput(pads[4], game::kPadA | game::kPadWiiA, 0, 80);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list closed ("));
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    CHECK_EQ(0, static_cast<int>(pads[4].m_stickY));

    // Disconnect port 4 for one frame while release mask and stick wait are set.
    pads[4].m_error = gfPadError::NO_CONTROLLER;
    host::fakes::setPadConnected(4, false);
    setPadInput(pads[4], game::kPadA | game::kPadWiiA, 0, 80);
    stepFrame(pads);

    // Reconnect port 4 holding the same button and stick: neither mask nor stick
    // wait may have stuck across the disconnect.
    pads[4].m_error = gfPadError::NONE;
    host::fakes::setPadConnected(4, true);
    setPadInput(pads[4], game::kPadA | game::kPadWiiA, 0, 80);
    stepFrame(pads);
    CHECK_EQ(static_cast<u32>(game::kPadA | game::kPadWiiA), pads[4].m_buttonsCurrentFrame.bits);
    CHECK_EQ(80, static_cast<int>(pads[4].m_stickY));
    menu::modeSelect::detach();
}

TEST(drill_list, training_start_match_writes_substage_zero_and_hazard_off_byte)
{
    seedRecordingAndStartPath();
    host::fakes::setTrainingSelectRunning(true);

    // Pre-fill +0x24 and +0x25 with non-zero bytes so defaults must actively clear them.
    u8* stageData = reinterpret_cast<u8*>(g_GameGlobal->m_selStageData);
    stageData[0x24] = 0xAA;
    stageData[0x25] = 0xBB;

    menu::training::MatchSetup setup = {0x00, 0x00, 0x07, 0x07, 0x21};
    const char* why = menu::training::startMatch(setup, 0, NULL);
    CHECK(why == NULL);
    CHECK_EQ(0, static_cast<int>(stageData[0x24]));
    CHECK_EQ(0, static_cast<int>(stageData[0x25]));

    // Explicit Looks with hazardOff = 1 writes +0x24 = 0, +0x25 = 1.
    host::fakes::reset();
    seedRecordingAndStartPath();
    host::fakes::setTrainingSelectRunning(true);
    stageData = reinterpret_cast<u8*>(g_GameGlobal->m_selStageData);
    stageData[0x24] = 0xAA;
    stageData[0x25] = 0x00;

    menu::training::Looks looks = {0, 0, 0, 0, 0x0400, 1};
    why = menu::training::startMatch(setup, 0, &looks);
    CHECK(why == NULL);
    CHECK_EQ(0, static_cast<int>(stageData[0x24]));
    CHECK_EQ(1, static_cast<int>(stageData[0x25]));
}

TEST(drill_list, browser_load_passes_recording_hazard_off_to_stage_data)
{
    for (int haz = 0; haz <= 1; haz++)
    {
        host::fakes::reset();
        seedRecordingAndStartPath();
        // Rewrite the seeded recording with hazardOff = haz.
        u8 rec[storage::kRecordingMinBytes];
        memcpy(rec, host::card::data("260102-030405.tmr"), sizeof(rec));
        storage::FileHeader* hdr = reinterpret_cast<storage::FileHeader*>(rec);
        storage::RecordingInfo* info = reinterpret_cast<storage::RecordingInfo*>(rec + sizeof(storage::FileHeader));
        info->stage = 0x21;
        info->hazardOff = static_cast<u8>(haz);
        hdr->checksum = storage::checksum(rec + storage::kChecksumFrom, hdr->size - storage::kChecksumFrom);
        host::card::put("260102-030405.tmr", rec, sizeof(rec));

        u8* stageData = reinterpret_cast<u8*>(g_GameGlobal->m_selStageData);
        stageData[0x24] = 0xCC;
        stageData[0x25] = 0xDD;

        gfPadStatus pads[iface::kPadCount];
        initPads(pads, 0x01u);
        host::fakes::setMenuPort(0);
        host::fakes::setTrainingSelectRunning(true);
        menu::modeSelect::attach();
        stepFrame(pads);

        tapDown(pads, 0, kAllModesSavedSetupsRow);
        setPadInput(pads[0], kButtonA);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        for (int i = 0; i < 4; i++)
        {
            menu::modeSelect::onRender(0);
            stepFrame(pads);
        }

        setPadInput(pads[0], kButtonA);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        for (int i = 0; i < 6; i++)
        {
            menu::modeSelect::onRender(0);
            stepFrame(pads);
        }

        CHECK_EQ(0, static_cast<int>(stageData[0x24]));
        CHECK_EQ(haz, static_cast<int>(stageData[0x25]));
        menu::modeSelect::detach();
    }
}

TEST(drill_list, per_controller_footer_and_browser_labels)
{
    seedRecordingAndStartPath();
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, (1u << 0) | (1u << 4), gfPadType::WIIMOTE);
    host::fakes::setMenuPort(0);
    menu::modeSelect::attach();
    stepFrame(pads); // neutral clears wait-release

    // GC owner draws minimal 2-item GC footer strip (Select / Close), All Modes section & L/R banner pills.
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("Training Mode"));
    CHECK(canvasDrew("All Modes"));
    CHECK(canvasDrew("L"));
    CHECK(canvasDrew("R"));
    CHECK(canvasDrew("A"));
    CHECK(canvasDrew("Select"));
    CHECK(canvasDrew("B"));
    CHECK(canvasDrew("Close"));
    CHECK(!canvasDrew("Recordings"));
    CHECK(!canvasDrew("Quick Setup"));

    // Sideways Wii Remote takes over -> draws Sideways minimal footer & -/+ banner pills immediately.
    setPadInput(pads[4], game::kPadWiiA);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("-"));
    CHECK(canvasDrew("+"));
    CHECK(canvasDrew("2"));
    CHECK(canvasDrew("1"));

    // Open Saved Lab Setups via All Modes on Sideways -> Sideways badges, page pills, delete confirm.
    tapDown(pads, 4, kAllModesSavedSetupsRow, game::kPadDDown);
    setPadInput(pads[4], game::kPadA | game::kPadWii2);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    for (int i = 0; i < 4; i++)
    {
        menu::modeSelect::onRender(0);
        stepFrame(pads);
    }
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("2"));
    CHECK(canvasDrew("Load"));
    CHECK(canvasDrew("Delete Setup"));
    CHECK(!canvasDrew("A"));
    CHECK(canvasDrew("1"));
    CHECK(canvasDrew("Back"));
    CHECK(canvasDrew("-"));
    CHECK(canvasDrew("Page 1/1"));
    CHECK(canvasDrew("+"));

    // Sideways A is no longer a delete hotkey; scroll down to Delete Setup row and tap 2 to arm confirm.
    setPadInput(pads[4], game::kPadWiiA);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    stepFrame(pads);
    setPadInput(pads[4], game::kPadDDown);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    stepFrame(pads);
    setPadInput(pads[4], game::kPadA | game::kPadWii2);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("2"));
    CHECK(canvasDrew("Delete"));
    CHECK(canvasDrew("2: Confirm"));
    CHECK(canvasDrew("1"));
    CHECK(canvasDrew("Cancel"));

    // Cancel delete, move back to row 0, and switch to Nunchuk -> Nunchuk browser badges & page pills (no C Delete).
    setPadInput(pads[4], game::kPadB | game::kPadWii1);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    stepFrame(pads);
    setPadInput(pads[4], game::kPadDUp);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    stepFrame(pads);
    setPadType(pads, 4, gfPadType::NUNCHUK);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("A"));
    CHECK(canvasDrew("Load"));
    CHECK(!canvasDrew("C"));
    CHECK(canvasDrew("Delete Setup"));
    CHECK(canvasDrew("B"));
    CHECK(canvasDrew("Back"));
    CHECK(canvasDrew("-"));
    CHECK(canvasDrew("Page 1/1"));
    CHECK(canvasDrew("+"));

    // Leave browser with Nunchuk B -> boot menu shows Nunchuk minimal footer (A/B) & -/+ pills.
    setPadInput(pads[4], game::kPadB | game::kPadWiiB);
    stepFrame(pads);
    setPadInput(pads[4], 0);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("A"));
    CHECK(canvasDrew("B"));
    CHECK(!canvasDrew("C"));
    menu::modeSelect::detach();
}

TEST(drill_list, scenarios_page_navigation_pending_handoff_and_section_cycling)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, (1u << 0) | (1u << 4), gfPadType::WII_CLASSIC);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads); // neutral clears wait-release

    // Starts on Page 0 (All Modes: 23 rows stable / 24 rows nightly).
    CHECK_EQ(0, static_cast<int>(menu::session().pendingScenario));

    tapDown(pads, 0, kAllModesCreditsRow);
    CHECK(host::log::contains("drills: row 1 Replays"));
    CHECK(host::log::contains("drills: row 2 Combo Lab"));
    CHECK(host::log::contains("drills: row 3 Techchase"));
    CHECK(host::log::contains("drills: row 4 Edgeguard"));
    CHECK(host::log::contains("drills: row 5 Shield Pressure"));
    CHECK(host::log::contains("drills: row 6 L-Cancel"));
    CHECK(host::log::contains("drills: row 7 Wavedash"));
    CHECK(host::log::contains("drills: row 8 Ledgedash"));
    CHECK(host::log::contains("drills: row 9 Powershield"));
    CHECK(host::log::contains("drills: row 10 Break the Targets!"));
    CHECK(host::log::contains("drills: row 11 Shield Drop"));
#if defined(TM_NIGHTLY) && TM_NIGHTLY
    CHECK(host::log::contains("drills: row 20 Character Training"));
    CHECK(host::log::contains("drills: row 21 Quick Setup"));
    CHECK(host::log::contains("drills: row 22 Saved Lab Setups"));
    CHECK(host::log::contains("drills: row 23 Credits"));
#else
    CHECK(!host::log::contains("Character Training"));
    CHECK(host::log::contains("drills: row 20 Quick Setup"));
    CHECK(host::log::contains("drills: row 21 Saved Lab Setups"));
    CHECK(host::log::contains("drills: row 22 Credits"));
#endif

    // X/Y/Z shortcuts are removed; move up 1 to Saved Lab Setups (row 21) and press A.
    setPadInput(pads[0], game::kPadX | game::kPadY | game::kPadZ);
    stepFrame(pads);
    CHECK(!host::log::contains("browser: opened"));
    CHECK(!host::log::contains("osdquick: opened"));
    CHECK(!host::log::contains("drills: credits opened"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadDUp);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK(host::log::contains("browser: opened for port 1"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], kButtonB);
    stepFrame(pads);
    CHECK(host::log::contains("browser: closed"));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // GC R cycles: Quick Start -> Scenarios -> Tech Practice -> Minigames & Tech -> Quick Start.
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Scenarios"));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Move down to row 3 in Scenarios (unified Shield Pressure / OoS, presetId = 4) and select it.
    for (int i = 0; i < 3; i++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    CHECK(host::log::contains("drills: row 3 Shield Pressure"));
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK(host::log::contains("drills: scenario 4 (Shield Pressure) armed"));
    CHECK(host::log::contains("drills: list closed (Shield Pressure)"));
    CHECK_EQ(4, static_cast<int>(menu::session().pendingScenario));
    CHECK_EQ(1, static_cast<int>(menu::session().page));
    CHECK_EQ(3, static_cast<int>(menu::session().row));
    CHECK_EQ(1, static_cast<int>(menu::session().labChosen));

    // Reopen with L+R: remembers Page 1 (Scenarios), Row 3 (Shield Pressure / OoS).
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list opened (L+R) for port 1, row 3 Shield Pressure"));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Verify rows 8..9 on Scenarios (P+ Multi-Hit SDI -> presetId = 9, then CC / ASDI-Down -> drill).
    for (int i = 0; i < 5; i++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    CHECK(host::log::contains("drills: row 8 SDI Training"));
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(9, static_cast<int>(menu::session().pendingScenario));
    CHECK(host::log::contains("drills: scenario 9 (SDI Training) armed"));

    // Reopen, select bottom row 9 (Crouch Cancelling, kScenarioCrouchCancel = 10) -> verify row 9 arms scenario 10.
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], kDpadDown);
    stepFrame(pads);
    CHECK(host::log::contains("drills: row 9 Crouch Cancel"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(0, static_cast<int>(menu::session().drill));
    CHECK_EQ(10, static_cast<int>(menu::session().pendingScenario));

    // Reopen, cycle R -> Tech & Arcade (Page 2) -> All Modes (Page 0),
    // select row 0 (Training Lab) -> clears drill & pendingScenario!
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Tech & Arcade"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page All Modes"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    // Per-tab RAM memory kept All Modes on Saved Lab Setups; move back to row 0 (Training Lab).
    for (int i = 0; i < kAllModesSavedSetupsRow; i++)
    {
        setPadInput(pads[0], game::kPadDUp);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(0, static_cast<int>(menu::session().pendingScenario));
    CHECK_EQ(static_cast<int>(drills::kDrillNone), static_cast<int>(menu::session().drill));
    CHECK(host::log::contains("drills: list closed (Training Lab)"));

    // Re-arm a scenario (Scenarios remembers row 9; move up to row 0 = Combo Lab, presetId = 1),
    // then detach with exit code 1 vs 0.
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    for (int i = 0; i < 9; i++)
    {
        setPadInput(pads[0], game::kPadDUp);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(1, static_cast<int>(menu::session().pendingScenario));
    // Exiting into a match (exitCode == 1) keeps pendingScenario armed for extra::scenarioPresetsAttach().
    gfSceneManager::getInstance()->unk1 = 1;
    menu::modeSelect::detach();
    CHECK_EQ(1, static_cast<int>(menu::session().pendingScenario));

    // Exiting Training CSS back to Solo menu (exitCode == 0) clears pendingScenario to 0.
    menu::modeSelect::attach();
    gfSceneManager::getInstance()->unk1 = 0;
    menu::modeSelect::detach();
    CHECK_EQ(0, static_cast<int>(menu::session().pendingScenario));

    // Verify section cycling works on Classic, Sideways Wii Remote, and Nunchuk.
    static const struct {
        u32 type;
        u32 nextBtn;
        u32 prevBtn;
    } kWiiCycles[] = {
        {gfPadType::WII_CLASSIC, game::kPadR, game::kPadL},
        {gfPadType::WIIMOTE, game::kPadDRight, game::kPadDLeft},
        {gfPadType::NUNCHUK, game::kPadStart, game::kPadWiiMinus},
    };
    for (u32 c = 0; c < sizeof(kWiiCycles) / sizeof(kWiiCycles[0]); c++)
    {
        host::fakes::reset();
        host::log::clear();
        initPads(pads, 1u << 4, kWiiCycles[c].type);
        host::fakes::setMenuPort(4);
        host::fakes::setTrainingSelectRunning(true);
        menu::modeSelect::attach();
        stepFrame(pads);

        setPadInput(pads[4], kWiiCycles[c].nextBtn);
        stepFrame(pads);
        CHECK(host::log::contains("drills: page Scenarios"));
        setPadInput(pads[4], 0);
        stepFrame(pads);

        setPadInput(pads[4], kWiiCycles[c].nextBtn);
        stepFrame(pads);
        CHECK(host::log::contains("drills: page Tech & Arcade"));
        setPadInput(pads[4], 0);
        stepFrame(pads);

        setPadInput(pads[4], kWiiCycles[c].prevBtn);
        stepFrame(pads);
        setPadInput(pads[4], 0);
        stepFrame(pads);

        setPadInput(pads[4], kWiiCycles[c].prevBtn);
        stepFrame(pads);
        CHECK(host::log::contains("drills: page All Modes"));
        menu::modeSelect::detach();
    }
}

TEST(drill_list, skill_drills_section_arms_drill_and_shows_personal_best)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // 2x R from All Modes reaches Page 2 (Tech & Arcade, 7 zero-scroll rows).
    for (int p = 0; p < 2; p++)
    {
        setPadInput(pads[0], game::kPadR);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    CHECK(host::log::contains("drills: page Tech & Arcade"));

    // Details card shows Best Streak placeholder when best == 0.
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("Tech & Arcade"));
    CHECK(canvasDrew("L-Cancel"));
    CHECK(canvasDrew("Best Streak"));
    CHECK(canvasDrew("--"));

    // Move down to Ledgedash (row 2 of Tech Practice) and select it -> arms drill 1, clears scenario, closes list.
    for (int i = 0; i < 2; i++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK(host::log::contains("drills: tech practice 1 (Ledgedash) armed"));
    CHECK_EQ(static_cast<int>(drills::kDrillLedgedash), static_cast<int>(menu::session().drill));
    CHECK_EQ(0, static_cast<int>(menu::session().pendingScenario));
    CHECK_EQ(0, static_cast<int>(menu::session().drillRan));
    CHECK_EQ(2, static_cast<int>(menu::session().page));
    CHECK_EQ(2, static_cast<int>(menu::session().row));

    // Detach into match (exitCode == 1) preserves armed drill for extra/drill_hud.cpp.
    gfSceneManager::getInstance()->unk1 = 1;
    menu::modeSelect::detach();
    CHECK_EQ(static_cast<int>(drills::kDrillLedgedash), static_cast<int>(menu::session().drill));

    // Simulate match finishing with best streak 8 -> returning to CSS auto-opens launcher
    // on Tech Practice row 2 showing "Best: 8" and clears drill/drillRan.
    menu::session().drillRan = 1;
    menu::session().best[drills::kDrillLedgedash] = 8;
    host::log::clear();
    menu::attachSession(host::fakes::block());
    menu::modeSelect::attach();
    CHECK(host::log::contains("drills: list opened (auto) for port 1, row 2 Ledgedash"));
    CHECK_EQ(static_cast<int>(drills::kDrillNone), static_cast<int>(menu::session().drill));
    CHECK_EQ(0, static_cast<int>(menu::session().drillRan));

    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("8"));
    menu::modeSelect::detach();
}

TEST(drill_list, tech_practice_eight_rows_and_recommendation_badges)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // Verify all 7 universal Tech Practice rows (Page 2) arm their exact DrillId on one page without scrolling.
    for (int p = 0; p < 2; p++)
    {
        setPadInput(pads[0], game::kPadR);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }

    static const u8 kExpectedDrills[4] = {
        drills::kDrillLCancel, drills::kDrillWavedash, drills::kDrillLedgedash, drills::kDrillPowershield
    };
    for (int r = 0; r < 4; r++)
    {
        if (r > 0)
        {
            setPadInput(pads[0], game::kPadL | game::kPadR);
            stepFrame(pads);
            setPadInput(pads[0], 0);
            stepFrame(pads);
            setPadInput(pads[0], kDpadDown);
            stepFrame(pads);
            setPadInput(pads[0], 0);
            stepFrame(pads);
        }
        if (r == 3)
        {
            host::canvas::clear();
            menu::modeSelect::onRender(0);
            CHECK(canvasDrew("Projectile CPU"));
        }
        setPadInput(pads[0], kButtonA);
        stepFrame(pads);
        CHECK_EQ(static_cast<int>(kExpectedDrills[r]), static_cast<int>(menu::session().drill));
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }

    // Verify recommendation chips on Scenarios (Shield Drop, Ledgetech, Slide-Off at rows 4..6).
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadL); // Tech Practice -> Scenarios
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    // Scenarios rows 4..6 are Shield Drop, Ledgetech, Slide-Off.
    for (int s = 0; s < 4; s++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    static const char* const kDefenseBadges[3] = {"Platform Stage", "Wall Stage", "Platform Stage"};
    for (int i = 0; i < 3; i++)
    {
        host::canvas::clear();
        menu::modeSelect::onRender(0);
        CHECK(canvasDrew(kDefenseBadges[i]));
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    menu::modeSelect::detach();
}

TEST(drill_list, boot_b_tap_closes_and_hold_forwards_to_css_back_gauge)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // 1. Tap B (< 14f held then released) on Boot Menu root cleanly closes to CSS
    //    without leaking B to CSS.
    for (int f = 0; f < 4; f++)
    {
        setPadInput(pads[0], kButtonB);
        stepFrame(pads);
        CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits);
    }
    CHECK(!host::log::contains("drills: list closed (B)"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list closed (B)"));
    CHECK_EQ(1, static_cast<int>(menu::session().labChosen));

    // 2. On CSS, B is 100% native Brawl: pressing B does NOT hijack back to Boot Menu.
    host::log::clear();
    setPadInput(pads[0], kButtonB);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: list opened"));
    CHECK_EQ(static_cast<u32>(kButtonB), pads[0].m_buttonsCurrentFrame.bits);
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // 3. Reopen via L+R, then Hold B (>= 14f) on Boot Menu root: closes Boot Menu and
    //    leaves B unmasked so Brawl's native scSelctCharacter BACK hold gauge runs.
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: list opened (L+R) for port 1"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    host::log::clear();
    for (int f = 0; f < 13; f++)
    {
        setPadInput(pads[0], kButtonB);
        stepFrame(pads);
        CHECK(!host::log::contains("drills: hold B -> CSS BACK hold gauge"));
        CHECK_EQ(0u, pads[0].m_buttonsCurrentFrame.bits);
    }
    setPadInput(pads[0], kButtonB);
    stepFrame(pads);
    CHECK(host::log::contains("drills: hold B -> CSS BACK hold gauge"));
    CHECK(host::log::contains("drills: list closed (B)"));
    CHECK_EQ(static_cast<u32>(kButtonB), pads[0].m_buttonsCurrentFrame.bits);
    menu::modeSelect::detach();
}

TEST(drill_list, y_quick_osds_patches_osd_area_in_place_without_clobbering_other_areas)
{
    // Build a full 16-area v2 settings file on the fake SD card with custom non-OSD areas.
    main::loadSettings(host::fakes::block());
    main::settings().general.ledgeMaxFrames = 55;
    main::settings().controls.advanceButton = main::kAdvanceX;
    main::settings().display.hitboxes = 2;
    main::settings().osd.wavedash = 1;
    main::settings().osd.lCancel = 1;
    main::settings().osd.maxMessages = 4;

    u8 origFile[storage::kSettingsFileCap];
    memset(origFile, 0, sizeof(origFile));
    storage::FileHeader* oh = reinterpret_cast<storage::FileHeader*>(origFile);
    storage::SettingsHead* ohead = reinterpret_cast<storage::SettingsHead*>(origFile + sizeof(storage::FileHeader));
    u32 at = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
    u16 areaCount = 0;
    u32 bodyBytes = storage::writeAreas(origFile + at, sizeof(origFile) - at, at,
                                        reinterpret_cast<const u8*>(&main::settings()), storage::kAllAreas, areaCount);
    REQUIRE(bodyBytes > 0 && areaCount == 21);
    ohead->areaCount = areaCount;
    ohead->layout = main::kSettingsVersion;
    oh->magic = storage::kSettingsMagic;
    oh->format = storage::kSettingsFormat;
    oh->headerSize = sizeof(storage::FileHeader);
    oh->size = at + bodyBytes;
    oh->sequence = 7;
    oh->checksum = storage::checksum(origFile + storage::kChecksumFrom, oh->size - storage::kChecksumFrom);

    // Pure patchOsdAreaInFile test: changes kAreaOsd only; all other 15 areas stay byte-for-byte identical.
    main::OsdSettings editedOsd = main::settings().osd;
    editedOsd.wavedash = 0;
    editedOsd.dashback = 1;
    editedOsd.maxMessages = 6;
    editedOsd.preset = main::kOsdPresetCustom;

    u8 patched[storage::kSettingsFileCap];
    u32 patchedSize = 0;
    REQUIRE(menu::quickSetup::patchOsdAreaInFile(origFile, oh->size, editedOsd, patched, sizeof(patched), 8, patchedSize));
    CHECK_EQ(static_cast<int>(storage::kOk),
             storage::checkHeader(patched, patchedSize, storage::kSettingsMagic, storage::kSettingsFormat, true));

    const storage::SettingsHead* phead = reinterpret_cast<const storage::SettingsHead*>(patched + sizeof(storage::FileHeader));
    CHECK_EQ(21, static_cast<int>(phead->areaCount));
    CHECK_EQ(static_cast<int>(main::kSettingsVersion), static_cast<int>(phead->layout));

    // Read patched file back into fresh defaults and confirm EVERY non-OSD area survived verbatim.
    main::Settings restored;
    main::Settings before = main::settings();
    main::resetSettings();
    storage::AreaStats stats;
    REQUIRE(storage::readAreas(patched, patchedSize, at, phead->areaCount,
                               reinterpret_cast<u8*>(&main::settings()), storage::kAllAreas, stats));
    restored = main::settings();
    CHECK_EQ(21u, stats.copied);
    CHECK_EQ(0u, stats.grown);
    CHECK_EQ(0u, stats.reset);
    CHECK_EQ(55, static_cast<int>(restored.general.ledgeMaxFrames));
    CHECK_EQ(static_cast<int>(main::kAdvanceX), static_cast<int>(restored.controls.advanceButton));
    CHECK_EQ(2, static_cast<int>(restored.display.hitboxes));
    CHECK_EQ(0, static_cast<int>(restored.osd.wavedash));
    CHECK_EQ(1, static_cast<int>(restored.osd.dashback));
    CHECK_EQ(6, static_cast<int>(restored.osd.maxMessages));
    // Restore original settings before testing interactive Y: OSDs UI flow.
    memcpy(&main::settings(), &before, sizeof(main::Settings));

    // Interactive Y: OSDs flow from Boot Menu -> opens screen, edits Max OSDs, backs out -> saves to SD + live block.
    host::card::put("settings-a.bin", origFile, oh->size);
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // Open Quick Setup via All Modes utility row + A (Y shortcut removed).
    setPadInput(pads[0], game::kPadY);
    stepFrame(pads);
    CHECK(!menu::quickSetup::isOpen());
    setPadInput(pads[0], 0);
    stepFrame(pads);
    tapDown(pads, 0, kAllModesQuickSetupRow);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK(menu::quickSetup::isOpen());
    CHECK(host::log::contains("osdquick: opened for port 1"));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Edit main-view row 3 (Input Viewer: 0 -> 1), then enter All OSDs > (row 6), move to row 1 (Max OSDs: 4 -> 5), back out and save.
    for (int i = 0; i < 3; i++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    setPadInput(pads[0], game::kPadDRight);
    stepFrame(pads);
    CHECK_EQ(1, static_cast<int>(main::settings().display.inputViewer));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    for (int i = 0; i < 3; i++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    setPadInput(pads[0], kButtonA); // Enter All OSDs sub-view
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Row 0 = Drill Auto OSDs, Row 1 = Max OSDs (moved to top of All OSDs).
    setPadInput(pads[0], kDpadDown);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], game::kPadDRight);
    stepFrame(pads);
    CHECK_EQ(5, static_cast<int>(main::settings().osd.maxMessages));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Press B to exit All OSDs back to Quick Setup main view, then B again to flush to settings-b.bin (sequence 8).
    setPadInput(pads[0], kButtonB);
    stepFrame(pads);
    CHECK(menu::quickSetup::isOpen());
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], kButtonB);
    stepFrame(pads);
    CHECK(!menu::quickSetup::isOpen());
    setPadInput(pads[0], 0);
    for (int i = 0; i < 4; i++)
    {
        menu::modeSelect::onRender(0);
        stepFrame(pads);
    }
    CHECK(host::card::has("settings-b.bin"));
    CHECK(host::log::contains("osdquick: saved to settings-b.bin (save 8"));
    menu::modeSelect::detach();
}

TEST(drill_list, y_quick_osds_blocks_edits_on_v1_and_newer_saves)
{
    static const u16 kLayouts[2] = {1u, static_cast<u16>(main::kSettingsVersion + 1)};
    static const char* const kNotes[2] = {"Older save on SD: upgrade in match", "Newer save on SD: read-only"};

    for (int c = 0; c < 2; c++)
    {
        host::fakes::reset();
        host::card::reset();
        host::log::clear();
        main::loadSettings(host::fakes::block());
        main::settings().osd.maxMessages = 4;
        main::settings().osd.wavedash = 1;

        u8 file[storage::kSettingsFileCap];
        memset(file, 0, sizeof(file));
        storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(file);
        storage::SettingsHead* head = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
        u32 at = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 areaCount = 0;
        u32 body = storage::writeAreas(file + at, sizeof(file) - at, at,
                                       reinterpret_cast<const u8*>(&main::settings()), storage::kAllAreas, areaCount);
        REQUIRE(body > 0);
        head->areaCount = areaCount;
        head->layout = kLayouts[c];
        h->magic = storage::kSettingsMagic;
        h->format = storage::kSettingsFormat;
        h->headerSize = sizeof(storage::FileHeader);
        h->size = at + body;
        h->sequence = 3;
        h->checksum = storage::checksum(file + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
        host::card::put("settings-a.bin", file, h->size);

        gfPadStatus pads[iface::kPadCount];
        initPads(pads, 1u << 0);
        host::fakes::setMenuPort(0);
        host::fakes::setTrainingSelectRunning(true);
        menu::modeSelect::attach();
        stepFrame(pads);

        // Open Quick Setup via All Modes utility row + A.
        tapDown(pads, 0, kAllModesQuickSetupRow);
        setPadInput(pads[0], kButtonA);
        stepFrame(pads);
        CHECK(menu::quickSetup::isOpen());
        setPadInput(pads[0], 0);
        stepFrame(pads);

        // Footer shows "Back" (not "Back & Save") and header shows the read-only/upgrade note.
        host::canvas::clear();
        menu::modeSelect::onRender(0);
        CHECK(canvasDrew(kNotes[c]));
        CHECK(canvasDrew("Back"));
        CHECK(!canvasDrew("Back & Save"));

        // Attempting to edit row 3 (Input Viewer) with Right or A, or Max OSDs (row 1) in All OSDs, must not mutate live settings.
        for (int i = 0; i < 3; i++)
        {
            setPadInput(pads[0], kDpadDown);
            stepFrame(pads);
            setPadInput(pads[0], 0);
            stepFrame(pads);
        }
        setPadInput(pads[0], game::kPadDRight);
        stepFrame(pads);
        CHECK_EQ(0, static_cast<int>(main::settings().display.inputViewer));
        setPadInput(pads[0], 0);
        stepFrame(pads);
        for (int i = 0; i < 3; i++)
        {
            setPadInput(pads[0], kDpadDown);
            stepFrame(pads);
            setPadInput(pads[0], 0);
            stepFrame(pads);
        }
        setPadInput(pads[0], kButtonA); // Enter All OSDs sub-view (row 6)
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
        setPadInput(pads[0], kDpadDown); // Row 1 = Max OSDs
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
        setPadInput(pads[0], game::kPadDRight);
        stepFrame(pads);
        CHECK_EQ(4, static_cast<int>(main::settings().osd.maxMessages));
        setPadInput(pads[0], 0);
        stepFrame(pads);
        setPadInput(pads[0], kButtonA);
        stepFrame(pads);
        CHECK_EQ(4, static_cast<int>(main::settings().osd.maxMessages));
        setPadInput(pads[0], 0);
        stepFrame(pads);

        // Close All OSDs -> Quick Setup -> Boot Menu; writes nothing to SD.
        setPadInput(pads[0], kButtonB);
        stepFrame(pads);
        CHECK(menu::quickSetup::isOpen());
        setPadInput(pads[0], 0);
        stepFrame(pads);
        setPadInput(pads[0], kButtonB);
        stepFrame(pads);
        CHECK(!menu::quickSetup::isOpen());
        setPadInput(pads[0], 0);
        for (int i = 0; i < 4; i++)
        {
            menu::modeSelect::onRender(0);
            stepFrame(pads);
        }
        CHECK(!host::card::has("settings-b.bin"));
        menu::modeSelect::detach();
    }
}

TEST(drill_list, y_quick_setup_partial_save_and_custom_presets)
{
    // 1. patchQuickSetupAreasInFile(NULL, 0, ...) produces a valid 3-area partial file
    //    ({kAreaGeneral, kAreaDisplay, kAreaOsd}) accepted silently by isQuickSetupPartialFile().
    menu::quickSetup::QuickSetupData qd;
    menu::quickSetup::defaultQuickSetupData(qd);
    qd.general.frameMeter = 2; // P1 + CPU
    qd.display.inputViewer = 1; // P1
    qd.display.hitboxes = 3; // Both
    qd.osd.timingBar = 1; // All

    u8 partial[storage::kSettingsFileCap];
    u32 partialSize = 0;
    REQUIRE(menu::quickSetup::patchQuickSetupAreasInFile(NULL, 0, qd, partial, sizeof(partial), 5, partialSize));
    REQUIRE(partialSize > sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
    const storage::SettingsHead* phead =
        reinterpret_cast<const storage::SettingsHead*>(partial + sizeof(storage::FileHeader));
    CHECK_EQ(3, static_cast<int>(phead->areaCount));

    main::resetSettings();
    storage::AreaStats pstats;
    REQUIRE(storage::readAreas(partial, partialSize, sizeof(storage::FileHeader) + sizeof(storage::SettingsHead),
                               phead->areaCount, reinterpret_cast<u8*>(&main::settings()), storage::kAllAreas, pstats));
    const storage::AreaEntry* pentries = reinterpret_cast<const storage::AreaEntry*>(
        partial + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
    CHECK_EQ(static_cast<int>(storage::kAreaGeneral), static_cast<int>(pentries[0].id));
    CHECK_EQ(static_cast<int>(storage::kAreaDisplay), static_cast<int>(pentries[1].id));
    CHECK_EQ(static_cast<int>(storage::kAreaOsd), static_cast<int>(pentries[2].id));
    CHECK_EQ(3u, pstats.copied);
    CHECK_EQ(0u, pstats.grown);
    CHECK_EQ(2, static_cast<int>(main::settings().general.frameMeter));
    CHECK_EQ(1, static_cast<int>(main::settings().display.inputViewer));
    CHECK_EQ(3, static_cast<int>(main::settings().display.hitboxes));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.timingBar));

    // 2. Patching a full 18-area file preserves kAreaControls + kAreaOsdPresets + kAreaDrillOsds while updating techTrackerOsd in kAreaCpu.
    main::settings().controls.advanceButton = main::kAdvanceZ;
    main::settings().osdPresets.customMask[0] = (1u << 19) | (1u << 7) | main::kOsdCustomSavedBit; // P+ Tech OSD + Powershield
    u8 fullFile[storage::kSettingsFileCap];
    memset(fullFile, 0, sizeof(fullFile));
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(fullFile);
    storage::SettingsHead* fhead = reinterpret_cast<storage::SettingsHead*>(fullFile + sizeof(storage::FileHeader));
    u32 at = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
    u16 ac = 0;
    u32 body = storage::writeAreas(fullFile + at, sizeof(fullFile) - at, at,
                                   reinterpret_cast<const u8*>(&main::settings()), storage::kAllAreas, ac);
    REQUIRE(body > 0 && ac == 21);
    fhead->areaCount = ac;
    fhead->layout = main::kSettingsVersion;
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = at + body;
    fh->sequence = 11;
    fh->checksum = storage::checksum(fullFile + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    qd.techTrackerOsd = 1;
    u8 patched[storage::kSettingsFileCap];
    u32 patchedSize = 0;
    REQUIRE(menu::quickSetup::patchQuickSetupAreasInFile(fullFile, fh->size, qd, patched, sizeof(patched), 12,
                                                       patchedSize));
    main::resetSettings();
    const storage::SettingsHead* outHead =
        reinterpret_cast<const storage::SettingsHead*>(patched + sizeof(storage::FileHeader));
    CHECK_EQ(21, static_cast<int>(outHead->areaCount));
    storage::AreaStats fstats;
    REQUIRE(storage::readAreas(patched, patchedSize, at, outHead->areaCount,
                               reinterpret_cast<u8*>(&main::settings()), storage::kAllAreas, fstats));
    CHECK_EQ(21u, fstats.copied);
    CHECK_EQ(static_cast<int>(main::kAdvanceZ), static_cast<int>(main::settings().controls.advanceButton));
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.techTrackerOsd));
    CHECK_EQ(main::settings().osdPresets.customMask[0], (1u << 19) | (1u << 7) | main::kOsdCustomSavedBit);

    // 3. Selecting Essentials in Quick Setup applies Essentials OSD mask without touching Home Lab custom slots.
    host::fakes::reset();
    host::card::reset();
    main::loadSettings(host::fakes::block());
    main::settings().osd.preset = main::kOsdPresetAllOff;
    main::settings().osd.wavedash = 0;
    main::settings().osd.lCancel = 0;
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);
    tapDown(pads, 0, kAllModesQuickSetupRow);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    REQUIRE(menu::quickSetup::isOpen());
    setPadInput(pads[0], 0);
    stepFrame(pads);
    // Step Preset Right from Off (0) -> Essentials (1).
    setPadInput(pads[0], game::kPadDRight);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    CHECK_EQ(static_cast<int>(main::kOsdPresetEssentials), static_cast<int>(main::settings().osd.preset));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.lCancel));
    setPadInput(pads[0], kButtonB);
    stepFrame(pads);
    menu::modeSelect::detach();
}

TEST(drill_list, return_from_match_reopens_but_stage_select_back_stays_closed)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // Arm a scenario (Scenarios row 0 = Combo Lab, preset 1) -> list closes.
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(1, static_cast<int>(menu::session().labChosen));
    CHECK_EQ(1, static_cast<int>(menu::session().pendingScenario));
    CHECK_EQ(0, static_cast<int>(menu::session().matchRan));
    CHECK_EQ(1, static_cast<int>(menu::session().page));
    CHECK_EQ(0, static_cast<int>(menu::session().row));

    // Advance from CSS to Stage Select (exitCode == 1), then press B on Stage
    // Select back to CSS without starting a match (matchRan stays 0).
    gfSceneManager::getInstance()->unk1 = 1;
    menu::modeSelect::detach();
    host::log::clear();
    menu::attachSession(host::fakes::block());
    menu::modeSelect::attach();
    CHECK(host::log::contains("drills: list stays closed (Training Lab chosen)"));
    CHECK(!host::log::contains("drills: list opened"));
    CHECK_EQ(1, static_cast<int>(menu::session().pendingScenario));

    // Same for an armed Skill Drill when backing out of Stage Select.
    menu::session().pendingScenario = 0;
    menu::session().drill = drills::kDrillLedgedash;
    gfSceneManager::getInstance()->unk1 = 1;
    menu::modeSelect::detach();
    host::log::clear();
    menu::attachSession(host::fakes::block());
    menu::modeSelect::attach();
    CHECK(host::log::contains("drills: list stays closed (Training Lab chosen)"));
    CHECK_EQ(static_cast<int>(drills::kDrillLedgedash), static_cast<int>(menu::session().drill));

    // Now simulate actually running a Training match (matchRan = 1) and
    // returning to CSS: Boot Mode Select MUST auto-reopen on the remembered page/row
    // and clear matchRan + armed scenario/drill.
    menu::session().pendingScenario = 1;
    menu::session().matchRan = 1;
    gfSceneManager::getInstance()->unk1 = 1;
    menu::modeSelect::detach();
    host::log::clear();
    menu::attachSession(host::fakes::block());
    menu::modeSelect::attach();
    CHECK(host::log::contains("drills: list opened (auto) for port 1, row 0 Combo Lab"));
    CHECK_EQ(0, static_cast<int>(menu::session().matchRan));
    CHECK_EQ(0, static_cast<int>(menu::session().pendingScenario));
    CHECK_EQ(static_cast<int>(drills::kDrillNone), static_cast<int>(menu::session().drill));
    menu::modeSelect::detach();
}

TEST(drill_list, minigames_and_tech_tab_and_locked_flags)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // L from All Modes wraps directly to Page 2 (Tech & Arcade: 8 rows stable / 9 rows nightly).
    // Row 4 = Float & DJC, Row 5 = Footstool, Row 6 = Item Training,
    // Row 7 = Character Training (nightly) / Break the Targets! (stable), Row 8 = Break the Targets! (nightly).
    setPadInput(pads[0], game::kPadL);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Tech & Arcade"));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    menu::session().best[drills::kDrillBreakTargets] = drills::packBreakTargetsBest(72800u);
    for (int step = 0; step < 6; step++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("Item Training"));
    CHECK(canvasDrew("5 Focuses"));
    setPadInput(pads[0], kDpadDown);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
#if defined(TM_NIGHTLY) && TM_NIGHTLY
    CHECK(canvasDrew("Character Training"));
    CHECK(canvasDrew("21 Fighters"));
    CHECK(canvasDrew("19 Drills"));
    setPadInput(pads[0], kDpadDown);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
#endif
    CHECK(canvasDrew("Tech & Arcade"));
    CHECK(canvasDrew("Break the Targets!"));
    CHECK(canvasDrew("Target Chains"));
    CHECK(canvasDrew("Personal Best"));
    CHECK(canvasDrew("72800"));

    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(static_cast<int>(drills::kDrillBreakTargets), static_cast<int>(menu::session().drill));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Reopen, move up to Row 4 (Float & DJC) and select it.
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    for (int step = 0; step < (kTechArcadeBttRow - 4); step++)
    {
        setPadInput(pads[0], game::kPadDUp);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("Float & DJC"));
    CHECK(canvasDrew("6 Float & DJC Cast"));
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(static_cast<int>(drills::kDrillFloatDjc), static_cast<int>(menu::session().drill));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("FLOAT & DJC"));

    // Verify Tech & Arcade clamps cleanly at its last row (row 7 stable / row 8 nightly).
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    for (int step = 0; step < (kTechArcadeLastRow - 4); step++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    host::log::clear();
    setPadInput(pads[0], kDpadDown);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: row "));
    menu::modeSelect::detach();
}

TEST(drill_list, char_training_visibility_and_selection)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

#if defined(TM_NIGHTLY) && TM_NIGHTLY
    // Nightly exposes Character Training at All Modes row 20 and Tech & Arcade row 7.
    tapDown(pads, 0, kAllModesCharTrainingRow);
    CHECK(host::log::contains("drills: row 20 Character Training"));
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("Character Training"));
    CHECK(canvasDrew("21 Fighters"));
    CHECK(canvasDrew("19 Drills"));

    // Selecting Character Training from All Modes arms kDrillCharTraining and closes the list.
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(static_cast<int>(drills::kDrillCharTraining), static_cast<int>(menu::session().drill));
    CHECK_EQ(0, static_cast<int>(menu::session().pendingScenario));
    CHECK(host::log::contains("drills: list closed (Character Training)"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("CHARACTER TRAINING"));

    // Reopen, wrap to Tech & Arcade, navigate to row 7 (Character Training), render, and arm it.
    menu::session().drill = drills::kDrillNone;
    setPadInput(pads[0], game::kPadL | game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    host::log::clear();
    setPadInput(pads[0], game::kPadL);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Tech & Arcade"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    tapDown(pads, 0, kTechArcadeCharTrainingRow);
    CHECK(host::log::contains("drills: row 7 Character Training"));
    host::canvas::clear();
    menu::modeSelect::onRender(0);
    CHECK(canvasDrew("Character Training"));
    CHECK(canvasDrew("21 Fighters"));
    CHECK(canvasDrew("19 Drills"));
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(static_cast<int>(drills::kDrillCharTraining), static_cast<int>(menu::session().drill));
    CHECK_EQ(0, static_cast<int>(menu::session().pendingScenario));
#else
    // Stable builds keep Character Training absent from both All Modes and Tech & Arcade.
    for (int step = 0; step < kAllModesCreditsRow; step++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
        host::canvas::clear();
        menu::modeSelect::onRender(0);
        CHECK(!canvasDrew("Character Training"));
    }
    CHECK(host::log::contains("drills: row 22 Credits"));
    CHECK(!host::log::contains("Character Training"));
    host::log::clear();
    setPadInput(pads[0], kDpadDown);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: row "));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    setPadInput(pads[0], game::kPadL);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Tech & Arcade"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    for (int step = 0; step < kTechArcadeLastRow; step++)
    {
        setPadInput(pads[0], kDpadDown);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
        host::canvas::clear();
        menu::modeSelect::onRender(0);
        CHECK(!canvasDrew("Character Training"));
    }
    CHECK(host::log::contains("drills: row 7 Break the Targets!"));
    CHECK(!host::log::contains("Character Training"));
    host::log::clear();
    setPadInput(pads[0], kDpadDown);
    stepFrame(pads);
    CHECK(!host::log::contains("drills: row "));
#endif
    menu::modeSelect::detach();
}

TEST(drill_list, golden_ratio_list_to_card_proportions)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    for (int a = 0; a < 2; a++)
    {
        bool wide = (a == 1);
        gfx::setWidescreen(wide);
        float ms = ui::style::menuScale();
        host::canvas::clear();
        menu::modeSelect::onRender(0);

        // Locate the right Details Card top border rect (W = 324 * ms, y = 94, H = 3)
        // and confirm All Modes (21 rows > 10 visible) renders the scrollbar track.
        float cardX0 = 0.0f, cardX1 = 0.0f;
        bool foundCard = false, foundScroll = false;
        for (int i = 0; i < host::canvas::rects(); i++)
        {
            const host::canvas::Rect& r = host::canvas::rect(i);
            if (!foundCard && r.x > 240.0f && r.y >= 93.0f && r.y <= 95.0f && r.width >= 320.0f * ms - 1.0f
                && r.height >= 2.0f && r.height <= 4.0f)
            {
                cardX0 = r.x;
                cardX1 = r.x + r.width;
                foundCard = true;
            }
            if (r.width >= 6.0f * ms - 0.5f && r.width <= 9.0f * ms + 0.5f && r.height >= 295.0f
                && r.height <= 310.0f)
            {
                foundScroll = true;
            }
        }
        CHECK(foundCard);
        CHECK(foundScroll);
        // Left column spans 36..256 (card starts 24 px right of kColBarRight: 3px gap + 8px scroll slot + 13px gutter).
        float barX0 = 320.0f + (36.0f - 320.0f) * ms;
        float barX1 = cardX0 - 24.0f * ms;
        CHECK(barX1 > barX0 + 215.0f * ms && barX1 < cardX0);
        float barW = barX1 - barX0;
        float cardW = cardX1 - cardX0;
        CHECK(cardW / barW >= 1.45f);
    }
    gfx::setWidescreen(false);
    menu::modeSelect::detach();
}

TEST(drill_list, boot_quick_setup_reset_data_two_tap_and_keeps_recordings)
{
    host::card::reset();
    menu::bests::detach();
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* sess = menu::attachSession(block);
    REQUIRE(sess != NULL);
    drills::recordPerCharBest(sess, drills::kDrillWavedash, 0x07, 9);
    menu::attachSession(block);
    for (int i = 0; i < 4; i++)
    {
        menu::bests::update();
    }
    REQUIRE(host::card::has("bests-a.bin"));
    u8 dummyRec[64];
    memset(dummyRec, 0x5A, sizeof(dummyRec));
    host::card::put("260202-010203.tmr", dummyRec, sizeof(dummyRec));

    menu::quickSetup::attach();
    menu::quickSetup::open(0, gfPadType::GCC);
    menu::quickSetup::Input in = {0, 0, 0, 0, gfPadType::GCC};
    // Step down 9 times to row 9 (Reset Data) and press A to open sub-view.
    for (int i = 0; i < 9; i++)
    {
        in.held = game::kPadDDown;
        menu::quickSetup::step(0, in);
        in.held = 0;
        menu::quickSetup::step(0, in);
    }
    in.pressed = game::kPadA;
    menu::quickSetup::step(0, in);
    in.pressed = 0;

    // Move to row 1 (Reset Personal Bests): 1st tap arms only; B disarms without leaving sub-view.
    in.held = game::kPadDDown;
    menu::quickSetup::step(0, in);
    in.held = 0;
    menu::quickSetup::step(0, in);
    in.pressed = game::kPadA;
    menu::quickSetup::step(0, in);
    CHECK_EQ(9, static_cast<int>(drills::getPerCharBest(sess, drills::kDrillWavedash, 0x07)));
    in.pressed = game::kPadB;
    menu::quickSetup::step(0, in);
    CHECK_EQ(9, static_cast<int>(drills::getPerCharBest(sess, drills::kDrillWavedash, 0x07)));

    // 2 taps on Reset Personal Bests clears RAM and writes zeroed v2 save to SD; recording stays intact.
    in.pressed = game::kPadA;
    menu::quickSetup::step(0, in);
    menu::quickSetup::step(0, in);
    for (int i = 0; i < 4; i++)
    {
        menu::bests::update();
    }
    CHECK_EQ(0, static_cast<int>(drills::getPerCharBest(sess, drills::kDrillWavedash, 0x07)));
    CHECK_EQ(0, static_cast<int>(sess->best[drills::kDrillWavedash]));
    CHECK(host::card::has("bests-b.bin"));
    CHECK(host::card::has("260202-010203.tmr"));

    // Reboot session from SD: Fox Wavedash PB reloads as 0!
    menu::quickSetup::detach();
    menu::bests::detach();
    memset(block, 0, iface::kSettingsBlockSize);
    sess = menu::attachSession(block);
    CHECK_EQ(0, static_cast<int>(drills::getPerCharBest(sess, drills::kDrillWavedash, 0x07)));
    CHECK_EQ(0, static_cast<int>(sess->best[drills::kDrillWavedash]));
    menu::bests::detach();
}

TEST(drill_list, all_modes_scroll_down_and_up_preserves_margin_and_clean_bounds)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // All Modes (section 0, 26 rows > 10 visible): scroll all the way down (0 -> 25)
    // and back up (25 -> 0), drawing every transition frame and verifying clean 60fps
    // rendering inside [kColTop, kCardBottom] with zero crashes.
    gfx::setWidescreen(true);
    for (int step = 0; step < 25; step++)
    {
        setPadInput(pads[0], game::kPadDDown);
        stepFrame(pads);
        host::canvas::clear();
        menu::modeSelect::onRender(0);
        setPadInput(pads[0], 0);
        stepFrame(pads);
        host::canvas::clear();
        menu::modeSelect::onRender(0);
    }
    for (int step = 0; step < 25; step++)
    {
        setPadInput(pads[0], game::kPadDUp);
        stepFrame(pads);
        host::canvas::clear();
        menu::modeSelect::onRender(0);
        bool drewModeText = false;
        for (int i = 0; i < host::canvas::runs(); i++)
        {
            const host::canvas::Run& r = host::canvas::run(i);
            if (r.x < 260.0f && r.y >= 80.0f && r.y <= 410.0f)
            {
                drewModeText = true;
            }
        }
        CHECK(drewModeText);
        setPadInput(pads[0], 0);
        stepFrame(pads);
        host::canvas::clear();
        menu::modeSelect::onRender(0);
    }
    gfx::setWidescreen(false);
    menu::modeSelect::detach();
}

TEST(drill_list, any_port_takeover_updates_controlling_port_and_rebuilds_css)
{
    gfPadStatus pads[iface::kPadCount];
    // Connect GC Port 1 (idx 0) and GC Port 3 (idx 2); start with Port 1 owning CSS.
    initPads(pads, (1u << 0) | (1u << 2));
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);
    CHECK_EQ(0, menu::training::controllingPort());

    // Port 3 presses D-Down in the launcher -> takes ownership and updates controllingPort.
    setPadInput(pads[2], game::kPadDDown);
    stepFrame(pads);
    CHECK_EQ(2, menu::training::controllingPort());

    // Port 3 presses A to launch Training Lab -> controllingPort stays 2 for CSS & match.
    setPadInput(pads[2], 0u);
    stepFrame(pads);
    setPadInput(pads[2], game::kPadA);
    stepFrame(pads);
    CHECK_EQ(2, menu::training::controllingPort());
    menu::modeSelect::detach();
}

TEST(drill_list, replays_row_launches_sq_replay_and_osd_quick_sfx)
{
    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);

    // Register a fake sqReplay sequence in simulated Wii RAM so isRam() accepts it.
    gfSequence* sqReplay = host::mem::make<gfSequence>();
    char* seqName = static_cast<char*>(host::mem::alloc(16));
    strcpy(seqName, "sqReplay");
    sqReplay->m_sequenceName = seqName;
    gfSceneManager* mgr = gfSceneManager::getInstance();
    mgr->m_sequences[0] = sqReplay;
    mgr->m_sequenceCount = 1;

    menu::modeSelect::attach();
    stepFrame(pads);

    // Quick Setup SFX check: subpage B plays kSoundMove, root close B plays kSoundBack.
    tapDown(pads, 0, kAllModesQuickSetupRow);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    REQUIRE(menu::quickSetup::isOpen());
    setPadInput(pads[0], 0);
    stepFrame(pads);
    // Move to All OSDs > (row 6) and open subpage.
    tapDown(pads, 0, 6);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    host::log::clear();
    setPadInput(pads[0], kButtonB); // back from All OSDs subpage -> kSoundMove
    stepFrame(pads);
    CHECK(menu::quickSetup::isOpen());
    char wantMove[32];
    char wantBack[32];
    snprintf(wantMove, sizeof(wantMove), "menu: sound %d", static_cast<int>(game::kSoundMove));
    snprintf(wantBack, sizeof(wantBack), "menu: sound %d", static_cast<int>(game::kSoundBack));
    CHECK(host::log::contains(wantMove));
    CHECK(!host::log::contains(wantBack));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    host::log::clear();
    setPadInput(pads[0], kButtonB); // close Quick Setup root -> kSoundBack
    stepFrame(pads);
    CHECK(!menu::quickSetup::isOpen());
    CHECK(host::log::contains(wantBack));
    CHECK(!host::log::contains(wantMove));
    setPadInput(pads[0], 0);
    stepFrame(pads);

    // Navigate back up to row 1 (Replays) and press A -> launches sqReplay.
    for (int i = 0; i < (kAllModesQuickSetupRow - 1); i++)
    {
        setPadInput(pads[0], game::kPadDUp);
        stepFrame(pads);
        setPadInput(pads[0], 0);
        stepFrame(pads);
    }
    host::log::clear();
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK(host::log::contains("drills: launching Vault Replays"));
    CHECK(host::log::contains("drills: list closed (Replays)"));
    CHECK(mgr->m_nextSequence == sqReplay);
    CHECK(mgr->m_nextScene == NULL);
    CHECK_EQ(0, mgr->unk1);
    CHECK_EQ(2, mgr->processStep);
    menu::modeSelect::detach();
}

TEST(drill_list, last_launched_mode_persists_to_sd_b_cancel_preserves_and_tabs_remember_rows)
{
    host::card::reset();
    menu::bests::detach();
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* s0 = menu::attachSession(block);
    REQUIRE(s0 != NULL);

    gfPadStatus pads[iface::kPadCount];
    initPads(pads, 1u << 0);
    host::fakes::setMenuPort(0);
    host::fakes::setTrainingSelectRunning(true);
    menu::modeSelect::attach();
    stepFrame(pads);

    // Flip to Page 1 (Scenarios), move to Row 2 (Edgeguard).
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    tapDown(pads, 0, 2);
    CHECK(host::log::contains("drills: row 2 Edgeguard"));

    // Flip to Page 2 (Tech & Arcade), move to Row 3 (Powershield), flip back L -> remembers Row 2 (Edgeguard)!
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    tapDown(pads, 0, 3);
    CHECK(host::log::contains("drills: row 3 Powershield"));
    host::log::clear();
    setPadInput(pads[0], game::kPadL);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Scenarios"));
    CHECK(host::log::contains("drills: row 2 Edgeguard"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    // Flip right back to Page 2 -> still on Row 3 (Powershield) in RAM and logs restored row!
    host::log::clear();
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    CHECK(host::log::contains("drills: page Tech & Arcade"));
    CHECK(host::log::contains("drills: row 3 Powershield"));
    setPadInput(pads[0], 0);
    stepFrame(pads);
    // Launch Powershield (Page 2, Row 3) -> persists to SD!
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    CHECK_EQ(2, static_cast<int>(menu::session().page));
    CHECK_EQ(3, static_cast<int>(menu::session().row));
    CHECK_EQ(drills::packLastMode(2u, 3u), menu::session().lastMode);
    for (int i = 0; i < 4; i++) menu::bests::update();
    REQUIRE(host::card::has("bests-a.bin"));
    menu::modeSelect::detach();

    // Simulate cold boot: Boot Menu opens directly on Page 2, Row 3 (Powershield)!
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* s1 = menu::attachSession(block);
    REQUIRE(s1 != NULL);
    CHECK_EQ(2, static_cast<int>(s1->page));
    CHECK_EQ(3, static_cast<int>(s1->row));
    host::log::clear();
    menu::modeSelect::attach();
    CHECK(host::log::contains("row 3 Powershield"));
    stepFrame(pads);

    // Browse to Page 0, Row 0 (Training Lab) and cancel with B tap: MUST NOT overwrite SD or lastMode!
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    int writesBeforeB = host::card::writes();
    setPadInput(pads[0], kButtonB);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    CHECK_EQ(writesBeforeB, host::card::writes());
    CHECK_EQ(2, static_cast<int>(menu::session().page));
    CHECK_EQ(3, static_cast<int>(menu::session().row));
    CHECK_EQ(drills::packLastMode(2u, 3u), menu::session().lastMode);
    menu::modeSelect::detach();

    // Second cold boot after B-cancel still opens on Powershield (Page 2, Row 3)!
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* s2 = menu::attachSession(block);
    REQUIRE(s2 != NULL);
    CHECK_EQ(2, static_cast<int>(s2->page));
    CHECK_EQ(3, static_cast<int>(s2->row));

    // Explicitly launching Training Lab (Page 0, Row 0) DOES update SD back to (0, 0).
    menu::modeSelect::attach();
    stepFrame(pads);
    setPadInput(pads[0], game::kPadR);
    stepFrame(pads);
    setPadInput(pads[0], 0);
    stepFrame(pads);
    setPadInput(pads[0], kButtonA);
    stepFrame(pads);
    for (int i = 0; i < 4; i++) menu::bests::update();
    menu::modeSelect::detach();

    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* s3 = menu::attachSession(block);
    REQUIRE(s3 != NULL);
    CHECK_EQ(0, static_cast<int>(s3->page));
    CHECK_EQ(0, static_cast<int>(s3->row));
    menu::bests::detach();
}
