// Slow-mo button latching across all 8 pad ports in src/main/display/display.cpp:
// Game Speed < 1 must latch short presses on Wii ports 4-7 just like GC ports 0-3.
#define TM_MODULE_MAIN 1

#include <gf/gf_application.h>
#include <gf/gf_pad_status.h>
#include <string.h>

#include "host/fakes.h"
#include "host/test.h"
#include "main/display/debug_draw.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/overlays.h"
#include "main/lab.h"
#include "main/settings.h"
#include "shared/game/mem.h"
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/log.h"

namespace tm {
namespace display {
    void inputCapture(const gfPadStatus*) {}
    void debugDrawCheck() {}
    bool boxesAvailable() { return false; }
    bool collisionAvailable() { return false; }
    void debugDrawBegin() {}
    void debugDrawEnd() {}
    void drawBoxes(Fighter*) {}
    void drawEcb(Fighter*) {}
    void drawStageCollision() {}
}
}

#include "main/display/display.cpp"

using namespace tm;

TEST(wii_display, slow_mo_latches_short_press_on_wii_port_4)
{
    gfPadStatus pads[iface::kPadCount];
    memset(pads, 0, sizeof(pads));
    for (int i = 0; i < iface::kPadCount; i++)
    {
        pads[i].m_error = static_cast<s8>(i == 4 ? gfPadError::NONE : gfPadError::NO_CONTROLLER);
        pads[i].m_controllerType = static_cast<gfPadType::PadType>(i < 4 ? gfPadType::GCC : gfPadType::WII_CLASSIC);
    }

    // Set frame rate to 30 fps (slow-mo: < 60).
    *reinterpret_cast<u16*>(g_gfApplication->raw + 0xF8) = 30;
    display::attach();

    // Pass 1: neutral.
    display::systemPads(pads);
    CHECK_EQ(0u, pads[4].m_buttonsPressedThisFrame.bits);

    // Pass 2: 1-pass press of A on Wii port 5 (index 4).
    pads[4].m_buttonsCurrentFrame.bits = game::kPadA;
    pads[4].m_buttonsPressedThisFrame.bits = game::kPadA;
    pads[4].m_buttonsPressedThisFrame2.bits = game::kPadA;
    display::systemPads(pads);
    CHECK_EQ(static_cast<u32>(game::kPadA), pads[4].m_buttonsPressedThisFrame.bits);

    // Pass 3 (before any game step): button already released, must STAY latched!
    pads[4].m_buttonsCurrentFrame.bits = 0;
    pads[4].m_buttonsPressedThisFrame.bits = 0;
    pads[4].m_buttonsPressedThisFrame2.bits = 0;
    display::systemPads(pads);
    CHECK_EQ(static_cast<u32>(game::kPadA), pads[4].m_buttonsPressedThisFrame.bits);
    CHECK_EQ(static_cast<u32>(game::kPadA), pads[4].m_buttonsPressedThisFrame2.bits);

    // Game step runs (capturePads clears pending), next pass has 0.
    display::capturePads(pads);
    pads[4].m_buttonsPressedThisFrame.bits = 0;
    pads[4].m_buttonsPressedThisFrame2.bits = 0;
    display::systemPads(pads);
    CHECK_EQ(0u, pads[4].m_buttonsPressedThisFrame.bits);
    display::detach();
}

TEST(wii_display, slow_mo_clears_latched_presses_when_paused_or_menu_open)
{
    gfPadStatus pads[iface::kPadCount];
    memset(pads, 0, sizeof(pads));
    for (int i = 0; i < iface::kPadCount; i++)
    {
        pads[i].m_error = static_cast<s8>(i == 0 ? gfPadError::NONE : gfPadError::NO_CONTROLLER);
        pads[i].m_controllerType = gfPadType::GCC;
    }

    *reinterpret_cast<u16*>(g_gfApplication->raw + 0xF8) = 30;
    display::attach();

    // Pass 1: neutral, Pass 2: press A in live slow-mo (latched).
    display::systemPads(pads, true);
    pads[0].m_buttonsCurrentFrame.bits = game::kPadA;
    pads[0].m_buttonsPressedThisFrame.bits = game::kPadA;
    pads[0].m_buttonsPressedThisFrame2.bits = game::kPadA;
    display::systemPads(pads, true);
    CHECK_EQ(static_cast<u32>(game::kPadA), pads[0].m_buttonsPressedThisFrame.bits);

    // Pass 3: match enters pause / Lab Menu while *rate is still 30 (< 60).
    // allowSlowLatch = false must drop pending presses instead of injecting them.
    pads[0].m_buttonsCurrentFrame.bits = 0;
    pads[0].m_buttonsPressedThisFrame.bits = 0;
    pads[0].m_buttonsPressedThisFrame2.bits = 0;
    display::systemPads(pads, false);
    CHECK_EQ(0u, pads[0].m_buttonsPressedThisFrame.bits);
    CHECK_EQ(0u, pads[0].m_buttonsPressedThisFrame2.bits);

    // Pass 4: returning to live slow-mo must NOT resurrect the cleared press.
    display::systemPads(pads, true);
    CHECK_EQ(0u, pads[0].m_buttonsPressedThisFrame.bits);
    display::detach();
}

TEST(wii_display, camera_mode_from_state_maps_all_modes_for_savestate_resync)
{
    // Normal camera (kind 2, trainingZoom false) -> kCameraNormal.
    CHECK_EQ(static_cast<int>(display::kCameraNormal),
             static_cast<int>(display::cameraModeFromState(2u, false)));

    // Zoom camera (kind 0xD or trainingZoom true) -> kCameraZoom.
    CHECK_EQ(static_cast<int>(display::kCameraZoom),
             static_cast<int>(display::cameraModeFromState(0xDu, true)));
    CHECK_EQ(static_cast<int>(display::kCameraZoom),
             static_cast<int>(display::cameraModeFromState(0xDu, false)));
    CHECK_EQ(static_cast<int>(display::kCameraZoom),
             static_cast<int>(display::cameraModeFromState(2u, true)));

    // Fixed camera (kind 0xC) wins even if Training's own pause option was Zoom.
    CHECK_EQ(static_cast<int>(display::kCameraFixed),
             static_cast<int>(display::cameraModeFromState(0xCu, false)));
    CHECK_EQ(static_cast<int>(display::kCameraFixed),
             static_cast<int>(display::cameraModeFromState(0xCu, true)));
}
