#include "main/lab_internal.h"

#include <cstdio>
#include <string.h>
#include <gf/gf_pad_status.h>

#include "extra/olimar_pikmin_logic.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/display/debug_draw.h"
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
#include "main/game/replay_takeover.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/record/record.h"
#include "main/savestate/savestate.h"
#include "main/savestate/settings.h"
#include "main/services.h"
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
#include "main/ui/pages/olimar.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/pages/pages.h"
#include "main/ui/settings_modal.h"
#include "main/ui/style.h"
#include "main/ui/suggested_osds.h"
#include "main/ui/watermark.h"
#include "shared/drill_session.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/game/stick.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/perf.h"
#include "shared/telemetry.h"

namespace tm {
namespace lab {
    using main::settings;


    namespace detail {
#ifdef __MWERKS__
        LabNet* s_net = NULL;
#else
        LabNet s_netHost;
        LabNet* s_net = &s_netHost;
#endif
    }
#ifndef __MWERKS__
    using detail::s_net;
    static ui::MenuState& s_menu = detail::s_netHost.menu;
#endif

#pragma dont_inline on
    static void capture(Raw* raw, const gfPadStatus* pads, bool resetWaits)
    {
        MatchPadState& st = detail::s_net->st;
        for (int i = 0; i < kPorts; i++)
        {
            bool conn = game::padConnectedInMatch(i, pads[i]);
            u8 type = static_cast<u8>(pads[i].m_controllerType);
            bool same = conn && raw[i].connected && type == raw[i].controllerType;
            if (resetWaits && !same)
            {
                st.releaseMask[i] = 0;
                st.stickWaitMask &= static_cast<u8>(~(1u << i));
                st.cStickWaitMask &= static_cast<u8>(~(1u << i));
                if (i == st.owner)
                {
                    st.nextCatHold = 0;
                    st.nextCatUsedFast = false;
                    memset(st.repeat, 0, sizeof(st.repeat));
                }
            }
            if (!conn)
            {
                memset(&raw[i], 0, sizeof(raw[i]));
                continue;
            }
            u32 held = pads[i].m_buttonsCurrentFrame.bits;
            raw[i].pressed = same ? (held & ~raw[i].held) : 0;
            raw[i].held = held;
            raw[i].stickX = pads[i].m_stickX;
            raw[i].stickY = pads[i].m_stickY;
            raw[i].rAnalog = static_cast<u8>(pads[i].m_rTriggerAnalog);
            raw[i].cStickX = pads[i].m_subStickX;
            raw[i].cStickY = pads[i].m_subStickY;
            raw[i].controllerType = type;
            raw[i].connected = true;
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    LabNet* detail::net()
    {
        return detail::s_net;
    }

    // which: 0 = Start pressed, 1 = Start held, 2 = pauseLab pressed.
    int detail::firstPadPort(const Raw* raw, int which)
    {
        for (int i = 0; i < kPorts; i++)
        {
            u32 w = which == 1 ? raw[i].held : raw[i].pressed;
            if (w == 0)
            {
                continue;
            }
            const game::InMatchPad& m = game::inMatchPad(raw[i].controllerType);
            if ((w & (which == 2 ? m.pauseLab : m.start)) != 0)
            {
                return i;
            }
        }
        return -1;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    // Strict diagonal reject for D-Pad Down Place CPU so rocking from D-Left /
    // D-Right (savestate load/save) on a worn GameCube D-pad never mis-triggers.
    // Combine raw[i].held with savestate::rawSystemHeld(i) because savestate::onPads
    // runs first and hides bound D-Left/D-Right bits from the live pad buffer.
    static bool dpadAxisCleanTap(const Raw* raw, const game::MatchState& m, u32 dirBit)
    {
        bool allowMinus = !minusBoundToFrameAdvance(m);
        bool allowCode = settings().controls.allowCodeMenu != 0;
        for (int i = 0; i < kPorts; i++)
        {
            u32 held = raw[i].held | savestate::rawSystemHeld(i);
            if ((raw[i].pressed & dirBit) == 0u)
            {
                continue;
            }
            if ((held & (kDpadLeft | kDpadRight)) != 0u)
            {
                continue;
            }
            if (dirBit == kDpadDown && allowCode && game::codeMenuChordHeld(raw[i].controllerType, held))
            {
                continue;
            }
            if (game::dpadModifierReady(raw[i].controllerType, held, allowMinus))
            {
                return true;
            }
        }
        return false;
    }

    static bool placeCpuActive()
    {
        return main::extraLoaded() && settings().controls.dpadDown == main::kDownPlaceCpu && !main::extraCpuInStandby()
               && detail::activeScenarioPreset() != ui::pages::kPresetTechchase;
    }

    static u32 dpadBits(const Raw* raw, const game::MatchState& m, bool held)
    {
        bool allowMinus = !minusBoundToFrameAdvance(m);
        bool allowCode = settings().controls.allowCodeMenu != 0;
        u32 mask = 0;
        for (int i = 0; i < kPorts; i++)
        {
            u32 w = (held ? raw[i].held : raw[i].pressed) & kDpadAll;
            if (allowCode && game::codeMenuChordHeld(raw[i].controllerType, raw[i].held))
            {
                w &= ~static_cast<u32>(kDpadDown);
            }
            if (w != 0 && game::dpadModifierReady(raw[i].controllerType, raw[i].held, allowMinus))
            {
                mask |= w;
            }
        }
        return mask;
    }

    // Bit 0: held on any port; bit 1: fresh press on any port.
    static int scanFa(const Raw* raw, bool dec)
    {
        int res = 0;
        u8 btn = dec ? settings().controls.rewindButton : settings().controls.advanceButton;
        for (int i = 0; i < kPorts; i++)
        {
            u32 held = raw[i].held;
            if (held == 0)
            {
                continue;
            }
            u32 bits = game::faButtonBits(raw[i].controllerType, btn, dec);
            if (held & bits)
            {
                res |= 1;
            }
            if (raw[i].pressed & bits)
            {
                res |= 2;
            }
        }
        return res;
    }

    static u32 faBits(u32 controllerType)
    {
        const main::ControlSettings& c = settings().controls;
        return game::faButtonBits(controllerType, c.advanceButton, false)
               | game::faButtonBits(controllerType, c.rewindButton, true);
    }

    // Removes `mask` from every button word of the record, edges included.
    static void hide(gfPadStatus& pad, u32 mask, bool mainStick, bool subStick)
    {
        if (mask != 0)
        {
            game::clearPadBits(pad, mask);
            if (game::hasAnalogTriggers(pad.m_controllerType))
            {
                if (mask & kButtonL)
                {
                    pad.m_lTriggerAnalog = 0;
                }
                if (mask & kButtonR)
                {
                    pad.m_rTriggerAnalog = 0;
                }
            }
        }
        if (mainStick)
        {
            pad.m_stickX = 0;
            pad.m_stickY = 0;
        }
        if (subStick)
        {
            pad.m_subStickX = 0;
            pad.m_subStickY = 0;
        }
    }

    static void hideAll(gfPadStatus* pads)
    {
        for (int i = 0; i < kPorts; i++)
        {
            hide(pads[i], kAllButtons, true, true);
        }
    }
    static bool stickOutsideDeadZone(int x, int y)
    {
        return x > kStickDeadZone || x < -kStickDeadZone || y > kStickDeadZone || y < -kStickDeadZone;
    }

    static bool frameAdvanceOn(const game::MatchState& m)
    {
        return settings().general.frameAdvance && m.running && m.training;
    }
#pragma dont_inline reset

    bool minusBoundToFrameAdvance(const game::MatchState& m)
    {
        return frameAdvanceOn(m) && (faBits(gfPadType::WIIMOTE) & game::kPadWiiMinus) != 0;
    }

    static bool dpadAllowed(const Raw& r, const game::MatchState& m)
    {
        return r.connected && game::dpadModifierReady(r.controllerType, r.held, !minusBoundToFrameAdvance(m));
    }

    static bool startOpensMenu()
    {
#ifdef __MWERKS__
        // menu_draw.cpp lives in extra; if extra failed to load (e.g. custom
        // stage occupied both item heaps), fall through to Brawl's pause menu
        // instead of freezing gameplay behind an invisible menu.
        return main::extraLoaded();
#else
        return true;
#endif
    }

#pragma dont_inline on
    // One fresh press of Start/+ on `pad`, whatever the controller does.
    static void injectStart(gfPadStatus& pad)
    {
        u32 bits = game::inMatchPad(pad.m_controllerType).start;
        pad.m_buttonsCurrentFrame.bits |= bits;
        pad.m_buttonsCurrentFrame2.bits |= bits;
        pad.m_buttonsPressedThisFrame.bits |= bits;
        pad.m_buttonsPressedThisFrame2.bits |= bits;
        pad.m_buttonsHeld.bits &= ~bits;
        pad.m_buttonsReleasedThisFrame.bits &= ~bits;
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    u8 detail::activeScenarioPreset()
    {
        return main::extraLoaded() ? ui::pages::scenarioMenuState()->preset : 0;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static bool spacingShortcutActive(u8 p)
    {
        return p == ui::pages::kPresetShieldDrop || p == ui::pages::kPresetLedgetech
               || p == ui::pages::kPresetSlideOff
               || (p == ui::pages::kPresetShieldPressure && ui::pages::scenarioMenuState()->shieldRole == 1);
    }

    static bool comboShortcutActive()
    {
        const main::ComboTrainerSettings& ct = settings().comboTrainer;
        return main::extraLoaded() && ct.enabled != 0 && ct.recoveryTrainer == 0 && !main::extraCpuInStandby()
               && ui::pages::practiceMenuState()->activeDrill == 0;
    }

    static bool comboLHeld(const game::MatchState& m)
    {
        if (detail::s_net == NULL)
        {
            return false;
        }
        const MatchPadState& st = detail::s_net->st;
        if (!m.running || !m.training || m.paused || st.open || !comboShortcutActive())
        {
            return false;
        }
        for (int i = 0; i < kPorts; i++)
        {
            if (st.sys[i].connected)
            {
                u32 lBit = game::inMatchPad(st.sys[i].controllerType).prevCat;
                if (lBit != 0 && (st.sys[i].held & lBit) != 0)
                {
                    return true;
                }
            }
        }
        return false;
    }
#pragma dont_inline reset

    static inline bool resetLeftPreset(u8 p)
    {
        return p != ui::pages::kPresetOff && p != ui::pages::kPresetComboLab;
    }

    bool comboLHeldOnPads(const gfPadStatus* pads)
    {
        if (detail::s_net == NULL)
        {
            return false;
        }
        game::MatchState m = game::matchState();
        if (!m.running || !m.training || m.paused || detail::s_net->st.open || pads == NULL)
        {
            return false;
        }
        bool comboOn = comboShortcutActive();
        u8 preset = detail::activeScenarioPreset();
        bool spaceOn = spacingShortcutActive(preset);
        bool rightBound = spaceOn || preset == ui::pages::kPresetTechchase || preset == ui::pages::kPresetEdgeguard;
        u32 dMask = rightBound ? (kDpadLeft | kDpadRight) : (resetLeftPreset(preset) ? kDpadLeft : 0u);
        const bool allowMinus = !minusBoundToFrameAdvance(m);
        const bool faNudge = frameAdvanceOn(m) && !comboOn && !olimarDpadActive(m);
        if (!faNudge && !comboOn && dMask == 0u)
        {
            return false;
        }
        const bool moveActive = faNudge && cpu::moveCpuActive();
        for (int i = 0; i < kPorts; i++)
        {
            if (!game::padConnectedInMatch(i, pads[i]))
            {
                continue;
            }
            u32 cur = pads[i].m_buttonsCurrentFrame.bits;
            u32 anyD = cur | pads[i].m_buttonsPressedThisFrame.bits;
            u32 type = static_cast<u32>(pads[i].m_controllerType);
            if (comboOn)
            {
                u32 lBit = game::inMatchPad(type).prevCat;
                if (lBit != 0 && (cur & lBit) != 0)
                {
                    return true;
                }
            }
            if ((anyD & kDpadAll) == 0u || !game::dpadModifierReady(type, cur, allowMinus))
            {
                continue;
            }
            if (faNudge && (moveActive || (cur & kButtonB) != 0u))
            {
                return true;
            }
            if ((anyD & dMask) != 0u && (rightBound || (anyD & kDpadRight) == 0u))
            {
                return true;
            }
        }
        return false;
    }

    bool olimarDpadActive(const game::MatchState& m)
    {
        u8 mode = extra::olimarDpadMode(settings().fighterMechanics);
        if (mode == main::kOlimarDpadOff || !m.running || !m.training || m.paused || comboLHeld(m)
            || resetLeftPreset(detail::activeScenarioPreset()) || ui::pages::practiceMenuState()->activeDrill != 0)
        {
            return false;
        }
        return main::extraOlimarP1();
    }

    // D-pad directions owned by Lab shortcuts (Up None, Shield Drop platform
    // cycle, Techchase platform stepping, active scenario reset/spacing, Combo Lab,
    // or Olimar D-Pad Mode), hidden from the game.
#pragma dont_inline on
    static u32 boundDpad(const game::MatchState& m)
    {
        if (!m.running || !m.training || m.paused)
        {
            return 0;
        }
        if (comboLHeld(m) || olimarDpadActive(m))
        {
            return kDpadAll;
        }
        const main::ControlSettings& c = settings().controls;
        u8 p = detail::activeScenarioPreset();
        bool spaceOn = spacingShortcutActive(p);
        const bool footstoolDrill = (ui::pages::practiceMenuState()->activeDrill == drills::kDrillFootstool);
        u32 up = (!footstoolDrill
                  && (c.dpadUp != main::kUpTaunt || p == ui::pages::kPresetShieldDrop || p == ui::pages::kPresetTechchase))
                     ? kDpadUp
                     : 0;
        // Mask D-Pad Down whenever bound to a training shortcut (Place CPU or
        // Frame Advance), even in Solo Standby or FA-blocked modes where the
        // action is a silent no-op, so it never leaks through as Down Taunt.
        u32 down = (c.dpadDown != main::kDownNone || p == ui::pages::kPresetTechchase) ? kDpadDown : 0;
        u32 left = (spaceOn || resetLeftPreset(p)) ? kDpadLeft : 0;
        u32 right = (spaceOn || p == ui::pages::kPresetTechchase || p == ui::pages::kPresetEdgeguard) ? kDpadRight : 0;
        return up | down | left | right;
    }

    static void hidePort(gfPadStatus& pad, u32 port, const game::MatchState& m, bool fighterPad)
    {
        if (detail::s_net == NULL)
        {
            return;
        }
        const MatchPadState& st = detail::s_net->st;
        if (st.open)
        {
            hide(pad, kAllButtons, true, true);
            return;
        }
        if (port >= kPorts || !game::padConnectedInMatch(static_cast<int>(port), pad))
        {
            return;
        }
        u32 type = static_cast<u32>(pad.m_controllerType);
        u32 mask = frameAdvanceOn(m) ? faBits(type) : 0;
        u32 dpad = boundDpad(m);
        if (fighterPad && m.running && m.training && !m.paused)
        {
            dpad |= savestate::boundBits();
            u32 drillFlags = main::extraDrill(0, NULL);
            if ((drillFlags & 4u) != 0u)
            {
                dpad |= kDpadLeft | kDpadRight;
            }
            if ((drillFlags & 16u) != 0u)
            {
                dpad |= kDpadDown;
            }
            if ((drillFlags & 64u) != 0u)
            {
                dpad |= kDpadUp;
            }
            if (frameAdvanceOn(m) && game::frozen()
                && (cpu::moveCpuActive() || (pad.m_buttonsCurrentFrame.bits & kButtonB) != 0u))
            {
                dpad |= kDpadAll;
            }
        }
        const bool swapBusy = main::extraFighterSwapBusy();
        if (swapBusy && m.running && m.training)
        {
            dpad |= kDpadAll;
        }
        if (settings().controls.allowCodeMenu != 0
            && game::codeMenuChordHeld(type, pad.m_buttonsCurrentFrame.bits))
        {
            dpad &= ~static_cast<u32>(kDpadDown);
        }
        mask |= game::dpadHideMask(type, pad.m_buttonsCurrentFrame.bits, dpad, (mask & game::kPadWiiMinus) == 0u,
                                   fighterPad);
        if (st.startState == kStartWait || (swapBusy && m.running && m.training))
        {
            mask |= game::inMatchPad(type).start;
        }
        hide(pad, mask | st.releaseMask[port], (st.stickWaitMask & (1u << port)) != 0,
             (st.cStickWaitMask & (1u << port)) != 0);
    }

    static void applyHiding(gfPadStatus* pads, const game::MatchState& m)
    {
        for (u32 i = 0; i < kPorts; i++)
        {
            hidePort(pads[i], i, m, false);
        }
    }
#pragma dont_inline reset

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static s8 stepSnapback(game::SnapbackAxis& ax, s8 raw)
    {
        return game::snapbackStepAxis(ax, raw);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // A fighter's controls come from the port's system pad (P+ reads it, the
    // pad thread writes it: stub's pad_hooks.cpp), so the lab's buttons are
    // taken out of the game's copy here, one by one: whatever is held with them
    // still reaches the fighter.
    void onFighterPad(u32 port, gfPadStatus* pad)
    {
        TM_PERF_SCOPE(kFighterPadLab);
        if (detail::s_net != NULL && port < 4u)
        {
            LabNet& net = *detail::s_net;
            if (!net.vsReadOnly && net.prevRan && !net.st.open && !net.st.exiting
                && settings().controls.snapbackFilter != 0
                && pad->m_controllerType == gfPadType::GCC
                && game::padConnectedInMatch(static_cast<int>(port), *pad))
            {
                u8 bit = static_cast<u8>(1u << port);
                if ((net.snapbackSteppedMask & bit) == 0u)
                {
                    net.snapbackSteppedMask |= bit;
                    net.snapbackOutX[port] = stepSnapback(net.snapback[port].x, static_cast<s8>(pad->m_stickX));
                    net.snapbackOutY[port] = stepSnapback(net.snapback[port].y, static_cast<s8>(pad->m_stickY));
                }
                pad->m_stickX = net.snapbackOutX[port];
                pad->m_stickY = net.snapbackOutY[port];
            }
        }
        display::inputFighterPad(port, pad);
        hidePort(*pad, port, game::matchState(), true);
    }

    static void updateReleaseWaits(const gfPadStatus* pads)
    {
        MatchPadState& st = detail::s_net->st;
        if (st.stickWaitMask != 0u)
        {
            if (st.stickWaitTicks > 0u)
            {
                st.stickWaitTicks--;
            }
            else
            {
                st.stickWaitMask = 0u;
            }
        }
        if (st.cStickWaitMask != 0u)
        {
            if (st.cStickWaitTicks > 0u)
            {
                st.cStickWaitTicks--;
            }
            else
            {
                st.cStickWaitMask = 0u;
            }
        }
        for (int i = 0; i < kPorts; i++)
        {
            st.releaseMask[i] &= st.sys[i].held;
            u8 bit = static_cast<u8>(1u << i);
            if ((st.stickWaitMask & bit)
                && (!st.sys[i].connected || !stickOutsideDeadZone(pads[i].m_stickX, pads[i].m_stickY)))
            {
                st.stickWaitMask &= static_cast<u8>(~bit);
            }
            if ((st.cStickWaitMask & bit)
                && (!st.sys[i].connected || !stickOutsideDeadZone(pads[i].m_subStickX, pads[i].m_subStickY)))
            {
                st.cStickWaitMask &= static_cast<u8>(~bit);
            }
        }
    }


    static void onSystemPads(gfPadStatus* pads, bool alreadyCaptured)
    {
        LabNet& net = *detail::s_net;
        MatchPadState& st = net.st;
        net.systemCalls++;
        if (!alreadyCaptured)
        {
            capture(st.sys, pads, true);
        }
        game::MatchState m = game::matchState();
        bool inPause = m.running && m.training && m.paused;
        bool inMatch = m.running && m.training && !m.paused;
        display::systemPads(pads, inMatch && !st.open && !st.exiting);
        if (st.exiting)
        {
            // The match is ending: no menu opens (Training's pause byte stays
            // set when the end starts from its pause, as after Finish, so Z
            // would find "in pause") and no press reaches the game.
            hideAll(pads);
            return;
        }
        const bool swapBusy = main::extraFighterSwapBusy();
        if (swapBusy && m.running && m.training)
        {
            for (int i = 0; i < kPorts; i++)
            {
                if (st.sys[i].connected)
                {
                    st.releaseMask[i] |= game::inMatchPad(st.sys[i].controllerType).start;
                }
            }
        }
        if (st.open && (!(st.openStart ? inMatch : inPause) || swapBusy))
        {
            closeMenu();
        }
        if (st.open)
        {
            main::extraLabMenuStep(-1, false);
        }
        else if (inPause && !swapBusy)
        {
            // Z on Finish is P+'s "reset the match" shortcut: left alone.
            if (game::trainingMenuCursor() != game::kTrainingMenuFinish)
            {
                int p = detail::firstPadPort(st.sys, 2);
                if (p >= 0)
                {
                    main::extraLabMenuStep(p, false);
                }
            }
        }
        else if (inMatch && !swapBusy)
        {
            int p = detail::firstPadPort(st.sys, 0);
            if (p >= 0)
            {
                if (startOpensMenu())
                {
                    if (st.startState == kStartIdle)
                    {
                        main::extraLabMenuStep(p, true);
                    }
                }
                else
                {
                    st.pausePort = static_cast<s8>(p);
                    if (frameAdvanceOn(m) && st.startState == kStartIdle)
                    {
                        st.startState = kStartWait;
                        st.startPort = static_cast<u8>(p);
                        st.startTimer = kStartWindow;
                        TM_LOG("lab: Start on port %d during frame advance\n", p + 1);
                    }
                }
            }
        }
        main::Settings& cfg = settings();
        // Live Combo Lab shortcuts: L + D-Pad adjusts CPU % (+/-1% L/R, +/-10% U/D);
        // bare D-Pad Down repositions CPU anchor in front of P1 (when not bound to FA).
        bool comboL = !swapBusy && comboLHeld(m);
        if (comboL)
        {
            u32 dp = dpadBits(st.sys, m, false);
            int delta = (dp & kDpadRight) ? 1 : ((dp & kDpadLeft) ? -1 : ((dp & kDpadUp) ? 10 : ((dp & kDpadDown) ? -10 : 0)));
            if (delta != 0)
            {
                int pct = static_cast<int>(cfg.cpu.percent) + delta;
                if (pct < 0)
                {
                    pct = 0;
                }
                else if (pct > 999)
                {
                    pct = 999;
                }
                cfg.cpu.percent = static_cast<u16>(pct);
                applyPercent(main::kSideCpu);
                storage::notice(storage::kNoticeOk, "CPU Damage: %d%%", pct);
            }
        }
        // D-Pad shortcuts when menu is closed in active training match.
        if (!comboL && !st.open && inMatch && !swapBusy)
        {
            bool handledFaNudge = false;
            if (frameAdvanceOn(m) && st.startState == kStartIdle && st.catchUp == 0 && !olimarDpadActive(m))
            {
                u32 heldB = 0u;
                u32 dpHeld = 0u;
                u32 dpEdge = 0u;
                const bool allowMinus = !minusBoundToFrameAdvance(m);
                for (int i = 0; i < kPorts; i++)
                {
                    if (!st.sys[i].connected
                        || !game::dpadModifierReady(st.sys[i].controllerType, st.sys[i].held, allowMinus))
                    {
                        continue;
                    }
                    if ((st.sys[i].held & kButtonB) != 0u)
                    {
                        heldB = 1u;
                    }
                    dpHeld |= st.sys[i].held & kDpadAll;
                    dpEdge |= st.sys[i].pressed & kDpadAll;
                }
                const bool fullNudge = heldB != 0u || cpu::moveCpuActive();
                u32 allowedMask = kDpadAll;
                if (!fullNudge)
                {
                    allowedMask = (cfg.controls.dpadUp == main::kUpNone) ? kDpadUp : 0u;
                    if (cfg.controls.dpadLeft == savestate::kLeftNone) allowedMask |= kDpadLeft;
                    if (cfg.controls.dpadRight == savestate::kRightNone) allowedMask |= kDpadRight;
                    if (cfg.controls.dpadDown == main::kDownNone && !placeCpuActive()
                        && detail::activeScenarioPreset() == ui::pages::kPresetOff)
                    {
                        allowedMask |= kDpadDown;
                    }
                    if (detail::activeScenarioPreset() == ui::pages::kPresetShieldDrop
                        || detail::activeScenarioPreset() == ui::pages::kPresetTechchase)
                    {
                        allowedMask &= ~kDpadUp;
                    }
                }
                u32 activeDir = dpHeld & allowedMask;
                if (activeDir != 0u)
                {
                    bool fire = (dpEdge & allowedMask) != 0u || (activeDir != st.faNudgePrev);
                    if (fire)
                    {
                        st.faNudgeHold = 0u;
                    }
                    else
                    {
                        if (st.faNudgeHold < 255u) st.faNudgeHold++;
                        if (st.faNudgeHold >= 12u && ((st.faNudgeHold - 12u) % 3u) == 0u)
                        {
                            fire = true;
                        }
                    }
                    st.faNudgePrev = static_cast<u8>(activeDir);
                    if (fire)
                    {
                        float dx = ((activeDir & kDpadRight) ? 1.5f : 0.0f) - ((activeDir & kDpadLeft) ? 1.5f : 0.0f);
                        float dy = ((activeDir & kDpadUp) ? 1.5f : 0.0f) - ((activeDir & kDpadDown) ? 1.5f : 0.0f);
                        game::FighterRef refs[game::kMaxFighters];
                        int fn = game::listFighters(refs, game::kMaxFighters);
                        for (int fi = 0; fi < fn; fi++)
                        {
                            if (refs[fi].cpu)
                            {
                                cpu::nudgePos(refs[fi].fighter, dx, dy);
                                if (refs[fi].partner != NULL)
                                {
                                    cpu::nudgePos(refs[fi].partner, dx, dy);
                                }
                            }
                        }
                    }
                    handledFaNudge = fullNudge || ((dpEdge & allowedMask) != 0u);
                }
                else
                {
                    st.faNudgeHold = 0u;
                    st.faNudgePrev = 0u;
                }
            }
            else
            {
                st.faNudgeHold = 0u;
                st.faNudgePrev = 0u;
            }
            if (handledFaNudge)
            {
                // Consumed by frozen Frame-Advance CPU micro-positioning.
            }
            else if (olimarDpadActive(m))
            {
                u32 dpHeld = dpadBits(st.sys, m, true);
                u32 dpPressed = dpadBits(st.sys, m, false);
                main::extraOlimarAction(main::kOlimarPreStep, dpHeld, dpPressed);
            }
            else
            {
                u32 dp = dpadBits(st.sys, m, false);
                if (dp != 0)
                {
                    u8 p = detail::activeScenarioPreset();
                    int call = -1;
                    if ((dp & kDpadDown) != 0)
                    {
                        bool allowDownFa = (ui::menuScope() == NULL || !ui::menuScope()->blockDpadDownFa);
                        if (p != ui::pages::kPresetTechchase && allowDownFa
                            && cfg.controls.dpadDown == main::kDownFrameAdvance)
                        {
                            cfg.general.frameAdvance ^= 1;
                            frameAdvanceChanged();
                        }
                        else if (p == ui::pages::kPresetTechchase)
                        {
                            call = main::kScenarioStepPosDown;
                        }
                        else if (p == ui::pages::kPresetOff && cfg.controls.dpadDown == main::kDownGiveItem
                                 && dpadAxisCleanTap(st.sys, m, kDpadDown))
                        {
                            call = main::kScenarioLabGiveItem;
                        }
                        else if (cfg.controls.dpadDown == main::kDownRandomCpu
                                 && !main::extraCpuInStandby() && !main::extraFighterSwapBusy()
                                 && dpadAxisCleanTap(st.sys, m, kDpadDown))
                        {
                            main::extraFighterSwapGrid(main::kSwapGridRandomCpu, NULL);
                        }
                        else if (placeCpuActive() && dpadAxisCleanTap(st.sys, m, kDpadDown))
                        {
                            call = main::kScenarioComboReposition;
                        }
                    }
                    if (call < 0 && (dp & kDpadUp) != 0)
                    {
                        if (p == ui::pages::kPresetShieldDrop) call = main::kScenarioCyclePlatform;
                        else if (p == ui::pages::kPresetTechchase) call = main::kScenarioStepPosUp;
                        else if (p == ui::pages::kPresetOff && cfg.controls.dpadUp == main::kUpGiveItem
                                 && ui::pages::practiceMenuState()->activeDrill != drills::kDrillFootstool
                                 && (main::extraDrill(0, NULL) & 64u) == 0u
                                 && dpadAxisCleanTap(st.sys, m, kDpadUp))
                        {
                            call = main::kScenarioLabGiveItem;
                        }
                        else if (cfg.controls.dpadUp == main::kUpRandomCpu
                                 && ui::pages::practiceMenuState()->activeDrill != drills::kDrillFootstool
                                 && (main::extraDrill(0, NULL) & 64u) == 0u
                                 && !main::extraCpuInStandby() && !main::extraFighterSwapBusy()
                                 && dpadAxisCleanTap(st.sys, m, kDpadUp))
                        {
                            main::extraFighterSwapGrid(main::kSwapGridRandomCpu, NULL);
                        }
                    }
                    if (call < 0 && p != ui::pages::kPresetOff)
                    {
                        if ((dp & kDpadUp) != 0)
                        {
                            // Handled above.
                        }
                        else if (spacingShortcutActive(p))
                        {
                            if ((dp & kDpadLeft) != 0) call = main::kScenarioSpacingCloser;
                            else if ((dp & kDpadRight) != 0) call = main::kScenarioSpacingFarther;
                        }
                        else if (p == ui::pages::kPresetTechchase && (dp & kDpadRight) != 0)
                        {
                            call = main::kScenarioTechchasePinSpot;
                        }
                        else if (p == ui::pages::kPresetEdgeguard && (dp & kDpadRight) != 0)
                        {
                            call = main::kScenarioEdgeguardSaveSpot;
                        }
                        else if (resetLeftPreset(p) && (dp & kDpadLeft) != 0)
                        {
                            call = main::kScenarioResetNow;
                        }
                    }
                    if (call >= 0)
                    {
                        main::extraScenarioCall(call);
                    }
                }
            }
        }
        // Frame Decrement: in frame advance a press steps back one frame; held
        // past the fixed 30f hold delay, repeats once per pass after the last arrives.
        static const u16 kFrameAdvanceHoldFrames = 30;
        int dec = scanFa(st.sys, true);
        bool hold = frameAdvanceOn(m) && !m.paused && !st.open && st.startState == kStartIdle && st.catchUp == 0;
        st.decrementHold = hold && (dec & 1) ? static_cast<u16>(st.decrementHold + 1) : 0;
        if (hold && ((dec & 2) || st.decrementHold > kFrameAdvanceHoldFrames))
        {
            record::rewindRequest((dec & 2) != 0);
        }
        updateReleaseWaits(pads);
        applyHiding(pads, m);
        if (st.startState == kStartInject && !st.startInjectedSystem && !m.paused && st.startPort < kPorts)
        {
            injectStart(pads[st.startPort]);
            st.startInjectedSystem = true;
        }
    }

    static void lockPercents(const game::MatchState& m)
    {
        if (!m.running)
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            int side = refs[i].cpu ? main::kSideCpu : main::kSideHuman;
            u16 percent = main::percentSetting(side);
            float target = game::i2f(percent);
            if (main::lockSetting(side))
            {
                bool mainDiff = game::damage(refs[i]) != target;
                float pDmg = game::partnerDamage(refs[i]);
                bool partnerDiff = pDmg >= 0.0f && pDmg != target;
                if (mainDiff || partnerDiff)
                {
                    game::setDamage(refs[i], percent);
                }
            }
        }
    }

    static void maintainPlayerShields(bool stepping)
    {
        if (!stepping)
        {
            return;
        }
        LabNet& net = *detail::s_net;
        u8 mode = settings().general.playerInfiniteShields;
        if (mode == cpu::kShieldsOff)
        {
            memset(net.playerShieldHit, 0, sizeof(net.playerShieldHit));
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].cpu)
            {
                continue;
            }
            int p = refs[i].playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            Fighter* bodies[2] = {refs[i].fighter, refs[i].partner};
            for (int sub = 0; sub < 2; sub++)
            {
                Fighter* f = bodies[sub];
                if (f == NULL || (sub == 1 && f == bodies[0]))
                {
                    continue;
                }
                const soModuleEnumeration* mods = game::fighterModules(f);
                if (mods == NULL)
                {
                    continue;
                }
                int status = game::fighterStatus(mods);
                if (status < 0)
                {
                    continue;
                }
                if (stepPlayerShield(mode, status, net.playerShieldHit[p][sub]))
                {
                    cpu::setShieldHealth(f, static_cast<float>(cpu::kShieldFull));
                }
            }
        }
    }

    static void logFighters(const game::MatchState& m)
    {
        if (detail::s_net->fightersLogged || !m.running)
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        if (n == 0)
        {
            return;
        }
        detail::s_net->fightersLogged = true;
        for (int i = 0; i < n; i++)
        {
            const game::FighterRef& r = refs[i];
            TM_LOG("fighters: entry %x player %d port %d %s fighter %08x partner %08x owner %08x damage %.1f\n",
                   r.entryId, r.playerNo + 1, r.port + 1, r.cpu ? "cpu" : "human", r.fighter, r.partner, r.owner,
                   game::damage(r));
        }
    }

    static void applyOverlays(bool live)
    {
        const main::Settings& s = settings();
        game::OverlayConfig config;
        config.groups[0] = s.overlay[main::kSideHuman].groups;
        config.groups[1] = s.overlay[main::kSideCpu].groups;
        config.techInvis = s.techInvis.mode;
        config.techDelay = s.techInvis.delay;
        config.hideModels = display::hiddenModels();
        config.quiet = ui::g_menuQuiet;
        main::extraOverlaysApply(live, config);
    }

    void onFighterInput(const iface::FighterInput* call)
    {
        if (detail::s_net == NULL)
        {
            return;
        }
        const MatchPadState& st = detail::s_net->st;
        game::MatchState m = game::matchState();
        u32 bound = boundDpad(m);
        bool fa = frameAdvanceOn(m);
        cpu::Owner who;
        if ((!fa && bound == 0) || !cpu::findOwner(call->input, call->entryId, who))
        {
            return;
        }
        int port = who.cpu ? -1 : game::playerPort(who.playerNo);
        bool validPort = static_cast<u32>(port) < kPorts;
        u32 type = (validPort && st.sys[port].connected)
                       ? static_cast<u32>(st.sys[port].controllerType)
                       : static_cast<u32>(port >= 4 ? gfPadType::WIIMOTE : gfPadType::GCC);
        // L or R as Frame Advance (or Decrement) Button: P+ also copies the
        // analog triggers into the fighter's variables (cpu/view.cpp), so they
        // are taken out here, before its scripts read them (GC / Classic only).
        if (fa && (who.cpu || game::hasAnalogTriggers(type)))
        {
            u32 triggers = faBits(type) & (kButtonL | kButtonR);
            if (triggers != 0)
            {
                Fighter* fighter = cpu::fighterOf(who.entryId, who.sub);
                if (triggers & kButtonL)
                {
                    cpu::hideAnalogTrigger(fighter, false);
                }
                if (triggers & kButtonR)
                {
                    cpu::hideAnalogTrigger(fighter, true);
                }
            }
        }
        if (bound == 0 || who.cpu || who.sub || type != gfPadType::WIIMOTE)
        {
            return;
        }
        u32* buttons = reinterpret_cast<u32*>(reinterpret_cast<u32>(call->input) + 0xC);
        if (validPort && dpadAllowed(st.sys[port], m))
        {
            *buttons &= ~kAppealAll;
        }
    }

    static void onGamePads(gfPadStatus* pads)
    {
        LabNet& net = *detail::s_net;
        MatchPadState& st = net.st;
        net.gameCalls++;
        if (game::frozen())
        {
            net.frozenGameCalls++;
        }
        capture(st.game, pads, false);
        display::capturePads(pads);
        game::MatchState m = game::matchState();
        bool inject = false;
        if (st.startState != kStartIdle && (m.paused || --st.startTimer <= 0))
        {
            st.startState = kStartIdle;
        }
        else if (st.startState == kStartWait && game::otherStopBits() == 0)
        {
            st.startState = kStartInject;
            st.startInjectedSystem = false;
        }
        else if (st.startState == kStartInject && st.startInjectedSystem)
        {
            inject = true;
            st.startState = kStartAwait;
        }
        bool want = frameAdvanceOn(m) && !m.paused && !st.open && st.startState == kStartIdle && !st.exiting;
        // The Start-opened lab menu holds the whole game. P+'s
        // pad read runs steps while Start is held despite our stop bit
        // (freeze.cpp), so the gameplay and camera tasks are paused instead.
        bool menuHold = st.open && st.openStart && m.running && !m.paused;
        bool startHeld = detail::firstPadPort(st.game, 1) >= 0;
        // Frame advance stops every task, HUD and camera
        // included, which would freeze Training's closing menu and close-up
        // camera: for kCatchUp steps after its pause only the gameplay
        // categories are paused.
        if (st.wasPaused && !m.paused && frameAdvanceOn(m))
        {
            st.catchUp = kCatchUp;
        }
        st.wasPaused = m.paused;
        if (!want)
        {
            st.catchUp = 0;
        }
        bool run = true;
        bool gameplayPaused = false;
        // Asked before every step: a rewind holds the game for its load,
        // then runs it to the frame and holds it there.
        int rewind = record::rewindStep();
        // No menu sounds while the lab loads and replays frames on its own.
        ui::g_menuQuiet = rewind != record::kRewindIdle;
        if (st.exiting)
        {
            // Training's operator must step to end the match (match.cpp), so
            // nothing is held: without Training's pause (Finish keeps it until
            // the scene ends) the fighters run on, inputless, for the end's
            // steps (a wait of 15, then the scene's end). Pausing the gameplay
            // tasks stops the end (observed, Mario vs Fox on Final Destination:
            // the operator reached 392, the scene never exited).
            st.hold = 0;
        }
        else if (menuHold)
        {
            st.hold = 0;
            run = false;
            gameplayPaused = startHeld;
        }
        else if (rewind != record::kRewindIdle)
        {
            st.hold = 0;
            run = rewind == record::kRewindRun;
        }
        else if (want && !main::extraFighterSwapBusy() && (st.catchUp > 0 || (startOpensMenu() && startHeld)))
        {
            st.catchUp -= st.catchUp > 0 ? 1 : 0;
            st.hold = 0;
            run = false;
            gameplayPaused = true;
        }
        else if (want)
        {
            // A press runs one step, holding past the hold delay runs the game:
            // adapted from ProjectPunch's frame_advance.cpp (MIT; see
            // THIRD_PARTY_NOTICES.md).
            static const u16 kFrameAdvanceHoldFrames = 30;
            int adv = scanFa(st.game, false);
            st.hold = (adv & 1) ? static_cast<u16>(st.hold + 1) : 0;
            run = (adv & 2) != 0 || st.hold > kFrameAdvanceHoldFrames;
            if (run)
            {
                net.advancedSteps++;
            }
        }
        else
        {
            st.hold = 0;
        }
        // The step before's frame went to its render callback (module.cpp
        // onRender) unless no picture followed (game/tracker.h); the coming
        // step's overlays, display and pads are set after. Off while Exit
        // ends the match.
        bool live = m.running && !m.paused && !st.exiting;
        {
            TM_PERF_SCOPE(kTrackerStep);
            game::trackerStep(live);
        }
        applyOverlays(live);
        display::step(m, st.open);
        if (main::extraInfoWanted())
        {
            main::extraInfoStep(net.prevRan);
        }
        // A game held by ProjectPunch's pause or frame advance (the same
        // stop bit) runs no step: the tracker, match timer and frame counts
        // stop. The steps of a match ending after Exit are not handed over.
        net.prevRan = run && m.running && !m.paused && !game::heldByOthers() && !st.exiting;
        game::trackerStepRuns(net.prevRan);
        game::setGameplayPaused(gameplayPaused);
        game::setCameraPaused(menuHold && startHeld);
        game::setFrozen(!run && !gameplayPaused);
        lockPercents(m);
        maintainPlayerShields(net.prevRan);
        if (net.prevRan && !st.open && olimarDpadActive(m))
        {
            main::extraOlimarAction(main::kOlimarPreStep, dpadBits(st.sys, m, true), 0u);
        }
        logFighters(m);
        net.snapbackSteppedMask = 0u;
        if (net.vsReadOnly || st.open || m.paused || !m.running || settings().controls.snapbackFilter == 0)
        {
            memset(net.snapback, 0, sizeof(net.snapback));
        }
        applyHiding(pads, m);
        if (st.exiting)
        {
            hideAll(pads);
        }
        else if (inject && st.startPort < kPorts)
        {
            injectStart(pads[st.startPort]);
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void detail::onSettingsUpgraded()
    {
        cpu::controlledByChanged();
        osdSettingsChanged();
        frameAdvanceChanged();
        main::extraCodeMenuSync();
        main::extraStageOptionsChanged();
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void onPads(u32 phase, gfPadStatus* pads)
    {
        if (detail::s_net == NULL)
        {
            return;
        }
        LabNet& net = *detail::s_net;
        MatchPadState& st = net.st;
        game::MatchState m = game::matchState();
        bool sysCaptured = false;
        if (phase == iface::kPadsSystem)
        {
            capture(st.sys, pads, true);
            sysCaptured = true;
            if (!net.vsReadOnly && !st.exiting && m.running && m.training && !main::extraFighterSwapBusy())
            {
                for (int i = 0; i < kPorts; i++)
                {
                    if (st.sys[i].connected
                        && game::quickExitChordTriggered(st.sys[i].controllerType, st.sys[i].held, st.sys[i].pressed))
                    {
                        TM_LOG("lab: quick exit chord on port %d\n", i + 1);
                        if (ui::settingsModalOpen())
                        {
                            st.upgradeNeutralMask = 0u;
                            game::setGameplayPaused(false);
                            game::setFrozen(false);
                        }
                        game::playMenuSound(game::kSoundBack);
                        exitMatch();
                        hideAll(pads);
                        display::clearPendingPads();
                        return;
                    }
                }
            }
        }
        if (!net.vsReadOnly && !st.exiting && m.running && ui::settingsModalOpen())
        {
            bool confirmed = false;
            if (phase == iface::kPadsSystem)
            {
                int active = -1;
                int firstNeutral = -1;
                int firstConn = -1;
                for (int i = 0; i < kPorts; i++)
                {
                    if (!st.sys[i].connected)
                    {
                        st.upgradeNeutralMask &= static_cast<u8>(~(1u << i));
                        continue;
                    }
                    if (firstConn < 0)
                    {
                        firstConn = i;
                    }
                    bool busy = st.sys[i].held != 0 || st.sys[i].stickX <= -kStickDeadZone
                                || st.sys[i].stickX >= kStickDeadZone || st.sys[i].stickY <= -kStickDeadZone
                                || st.sys[i].stickY >= kStickDeadZone;
                    u8 bit = static_cast<u8>(1u << i);
                    if (!busy)
                    {
                        st.upgradeNeutralMask |= bit;
                    }
                    if ((st.upgradeNeutralMask & bit) != 0u)
                    {
                        if (firstNeutral < 0)
                        {
                            firstNeutral = i;
                        }
                        if (busy && active < 0)
                        {
                            active = i;
                        }
                    }
                }
                if (active < 0)
                {
                    active = firstNeutral >= 0 ? firstNeutral : firstConn;
                }
                if (active >= 0)
                {
                    const Raw& r = st.sys[active];
                    ui::SettingsModalInput mi = {r.held, r.pressed, r.stickX, r.stickY, r.controllerType};
                    confirmed = main::extraSettingsModal(0u, &mi) != 0u;
                }
            }
            else if (phase == iface::kPadsGame)
            {
                capture(st.game, pads, false);
                bool startHeld = detail::firstPadPort(st.game, 1) >= 0;
                game::setFrozen(true);
                game::setGameplayPaused(startHeld);
                game::trackerStepRuns(false);
            }
            hideAll(pads);
            display::clearPendingPads();
            if (confirmed)
            {
                st.upgradeNeutralMask = 0u;
                detail::latchReleaseWaits();
                game::setGameplayPaused(false);
                game::setFrozen(false);
                detail::onSettingsUpgraded();
            }
            return;
        }
        st.upgradeNeutralMask = 0u;
        if (!net.vsReadOnly && !st.exiting && !st.open && !m.paused)
        {
            if (main::extraDrill(phase, pads) != 0u)
            {
                display::clearPendingPads();
                return;
            }
        }
        if (phase == iface::kPadsSystem)
        {
            onSystemPads(pads, sysCaptured);
        }
        else if (phase == iface::kPadsGame)
        {
            onGamePads(pads);
        }
    }

    void frameAdvanceChanged()
    {
        const main::Settings& cfg = settings();
        TM_LOG("lab: frame advance %s, button %d\n", cfg.general.frameAdvance ? "on" : "off",
               cfg.controls.advanceButton);
        if (!cfg.general.frameAdvance)
        {
            game::setFrozen(false);
            game::setGameplayPaused(false);
        }
        record::onFrameAdvanceChange(cfg.general.frameAdvance != 0);
    }

    // Text-width slot (gfx::textBox) of the pause-menu hint.
    enum { kSlotHint = gfx::kTextSlots - 2 };
    static const gfx::Rgba kYellow = 0xF2D45CFF;
    static const gfx::Rgba kBox = 0x0B1018D8;

    // 3P/4P matches place P4's portrait and damage readout in the bottom-right corner.
    static bool multiPlayerCornerOccupied()
    {
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const game::Tracked* t = game::tracked(i);
            if (t != NULL && t->used && !t->partner && t->playerNo >= 2)
            {
                return true;
            }
        }
        return false;
    }

    // The top band and the panel at the right as they are drawn this frame
    // (ui/hud_layout.h labBand): the Ledgedash HUD takes its room only while
    // it shows.
    static void setLayout(bool timer, int ledgeH, bool trainingSidebar)
    {
        using namespace ui::layout;
        setLabBand(labBand(timer, ledgeH, gfx::widescreen(), trainingSidebar));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static const char* pauseHint()
    {
        const MatchPadState& st = detail::s_net->st;
        int p = st.pausePort;
        if (static_cast<u32>(p) >= kPorts || !st.sys[p].connected)
        {
            p = game::primaryHumanPort();
            if (static_cast<u32>(p) >= kPorts || !st.sys[p].connected)
            {
                for (p = 0; p < kPorts && !st.sys[p].connected; p++)
                {
                }
            }
        }
        return game::pauseHint(static_cast<u32>(p) < kPorts ? st.sys[p].controllerType : 0u);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Info panels and OSD messages hide while the lab menu or pause is open.
    void onRender(u32 call, const game::MatchState& m)
    {
        if (detail::s_net == NULL)
        {
            return;
        }
        gfx::setWidescreen(game::widescreen());
        LabNet& net = *detail::s_net;
        MatchPadState& st = net.st;
        const main::Settings& cfg = settings();
        bool ro = net.vsReadOnly;
        const bool replaySess = game::replaySession();
        const bool replayModal = replaySess && game::replayModalOpen();
        bool modal = !ro && ui::settingsModalOpen();
        bool liveView = m.running && !m.paused && !st.open && !modal && !replayModal;
        bool info = liveView && main::extraInfoWanted();
        bool messages = liveView && osd::visible();
        // Z / ZL / - reopens the lab menu directly from Brawl Training's pause.
        bool hint = !ro && m.running && m.training && m.paused && !st.open && !modal;
        bool hud = ro || display::hudShown();
        int ledgeH = main::extraLedgeHud(false);
        bool trainingSidebar = !ro && cfg.display.hud != main::kMatchHudOff && ui::matchHudCounterShown();
        setLayout(hud, ledgeH, trainingSidebar);
        u32 drillBits = (!ro && liveView) ? main::extraDrill(2, NULL) : 0u;
        if (ro && liveView && cfg.general.frameMeter != main::kFrameMeterOff)
        {
            int maxP = 2;
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const game::Tracked* t = game::tracked(i);
                if (t != NULL && t->used && !t->partner && t->playerNo + 1 > maxP)
                {
                    maxP = t->playerNo + 1;
                }
            }
            if (maxP > 2)
            {
                ui::layout::Box cur = ui::layout::topBand();
                ui::layout::Box strip = ui::layout::frameMeterBox(gfx::widescreen(), maxP, true);
                ui::layout::Box merged = cur;
                if (merged.x1 <= merged.x0 || merged.y1 <= merged.y0)
                {
                    merged = strip;
                }
                else
                {
                    if (strip.x0 < merged.x0) merged.x0 = strip.x0;
                    if (strip.y0 < merged.y0) merged.y0 = strip.y0;
                    if (strip.x1 > merged.x1) merged.x1 = strip.x1;
                    if (strip.y1 > merged.y1) merged.y1 = strip.y1;
                }
                ui::layout::setLabBand(merged);
            }
        }
        bool drillHud = (drillBits & 1u) != 0u;
        bool ledgeVisible = ledgeH > 0;
        bool ledge = liveView && !drillHud && ledgeVisible;
        // Training leaves Brawl's own timer off: it is turned on here instead
        // (ui/match_hud.cpp), hidden while the Ledgedash HUD, Skill Drill HUD,
        // or settings update modal is shown.
        bool timer = !ro && !modal && m.running && hud && !drillHud && !ledgeVisible
                     && (!m.paused || st.open);
        if (timer)
        {
            main::extraMatchHud(0u, game::trackerFrame(), NULL);
        }
        u8 comboGen = ui::menuScratch()[ui::kComboResetScratchOffset];
        if (comboGen != net.comboResetGen)
        {
            net.comboResetGen = comboGen;
            game::resetComboDisplay();
        }
        bool comboHud = !ro && !modal && m.running && m.training && hud && !drillHud && !m.paused
                        && cfg.general.comboCounter != 0;
        if (comboHud)
        {
            game::FighterRef hmn;
            int comboPlayer = game::findFighter(false, hmn) ? hmn.playerNo : 0;
            main::extraMatchHud(1u, game::comboDisplayCount(comboPlayer), NULL);
        }
        if ((!ro || replaySess) && !modal && !replayModal && m.running && hud
            && cfg.display.hud == main::kMatchHudTimerOnly && !m.paused)
        {
            main::extraMatchHud(4u, 0, NULL);
        }
        if (m.running)
        {
            const bool replayAct = game::replayActive();
            if (net.prevReplayAct && !replayAct && net.displayAttached)
            {
                display::detach();
                display::attach();
            }
            net.prevReplayAct = replayAct;
            if (!ro || replaySess)
            {
                {
                    TM_PERF_SCOPE(kRender3d);
                    display::render3d(m);
                }
                if (!m.paused && !replayModal && cfg.comboTrainer.enabledMeters != 0)
                {
                    display::debugDrawBegin();
                    main::extraComboDraw(m);
                    display::debugDrawEnd();
                }
            }
            else if (!m.paused && cfg.inputViewerOpts.fighterTechOverlay != 0u && main::extraLoaded())
            {
                display::debugDrawBegin();
                main::extraTimingBarDraw(m);
                display::debugDrawEnd();
            }
            bool draw2d = !ro || (replaySess && !m.paused && !replayModal) || messages || info || ledge
                          || (!m.paused && !st.open && !replayModal && cfg.display.psaInspector != 0);
            if (draw2d)
            {
                gfx::begin();
                if (gfx::lineHeight(0.5f) > 0.0f)
                {
                    if (messages)
                    {
                        TM_PERF_SCOPE(kOsdDraw);
                        osd::draw();
                    }
                    if (info)
                    {
                        TM_PERF_SCOPE(kInfoDraw);
                        main::extraInfoDraw();
                    }
                    if (ledge)
                    {
                        TM_PERF_SCOPE(kLedgeHud);
                        main::extraLedgeHud(true);
                    }
                    if (hint)
                    {
                        const char* text = pauseHint();
                        if (text != st.lastHint)
                        {
                            gfx::forgetWidths();
                            st.lastHint = text;
                        }
                        const float hintScale = ui::style::scaleForCap(ui::style::kTypeMicro);
                        float hx = ui::layout::kHintRight - gfx::textWidth(text, hintScale);
                        gfx::textBox(kSlotHint, hx, ui::layout::kHintY, text, kYellow, kBox, hintScale, false);
                    }
                    if (!ro)
                    {
                        if (!modal)
                        {
                            display::render2d(m, st.open);
                            if (!m.paused && !st.open)
                            {
                                main::extraInputViewerDraw(m, st.open);
                                main::extraDiCompassDraw(m, st.open);
                            }
                        }
                        if (st.open && main::extraCredits(main::kCreditsAvailable | (0xFFu << 16)) == 0u)
                        {
                            TM_PERF_SCOPE(kMenuDraw);
                            main::extraMenuDraw(&ui::labMenu(), &net.menu);
                        }
                        else if (!modal)
                        {
                            main::extraMenuDraw(NULL, NULL);
                        }
                        main::extraSettingsModal(1u, NULL);
                    }
                    else if (!m.paused && !st.open && !replayModal)
                    {
                        if (replaySess)
                        {
                            main::extraInputViewerDraw(m, false);
                            main::extraDiCompassDraw(m, false);
                        }
                        main::extraPsaInspectorDraw(m, st.open);
                    }
                    if (hud && !ro && !modal && (drillBits & 2u) == 0u && !st.open && !multiPlayerCornerOccupied())
                    {
                        TM_PERF_SCOPE(kWatermark);
                        ui::drawWatermark();
                    }
                    if (!ro && m.running && m.training && !m.paused && !st.open && !modal && !drillHud
                        && !info && cfg.display.psaInspector == main::kPsaOff
                        && detail::activeScenarioPreset() == ui::pages::kPresetOff)
                    {
                        u8 ob = static_cast<u8>((cfg.osdPresets.flags & main::kOsdFlagOnboardMask)
                                                >> main::kOsdFlagOnboardShift);
                        if (ob < main::kOsdOnboardGraduated && net.onboardFrames < 660u)
                        {
                            ui::drawOnboardHint(net.onboardFrames);
                            if (!game::frozen())
                            {
                                net.onboardFrames++;
                            }
                        }
                    }
                }
                gfx::end();
            }
        }
        if (!ro && cfg.display.debugOverlay)
        {
            TM_PERF_SCOPE(kDebugOverlay);
            main::extraDebugOverlay(call, m);
        }
    }

    bool savestateBusy()
    {
        if (detail::s_net == NULL)
        {
            return false;
        }
        const MatchPadState& st = detail::s_net->st;
        return st.open || st.exiting || st.startState != kStartIdle || st.catchUp > 0
               || game::categoriesPaused() || main::extraFighterSwapBusy() || (main::extraDrill(0, NULL) & 2u) != 0u
               || ui::settingsModalOpen();
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void resetMatchTrackers()
    {
        osd::reset();
        game::advantageReset(detail::onAdvantage);
        game::techniquesReset(detail::onTechnique);
        main::extraMatchHud(2u, 0, NULL);
        main::extraInfoReset();
        if (detail::s_net != NULL)
        {
            memset(detail::s_net->playerShieldHit, 0, sizeof(detail::s_net->playerShieldHit));
            memset(detail::s_net->snapback, 0, sizeof(detail::s_net->snapback));
            detail::s_net->snapbackSteppedMask = 0u;
            detail::s_net->st.hold = 0;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Only the extra module (fighter_swap) calls this: keep exported.
#pragma force_active on
    void prepareSwap()
    {
        main::extraOverlaysClear();
        resetMatchTrackers();
    }
#pragma force_active reset

    // Before a save or load copies memory the colour overlays and hiding are
    // put back (a slot never holds them); the next step applies them again.
    void savestateCopying()
    {
        main::extraOverlaysClear();
        main::extraScenarioCall(main::kScenarioSavestateSaving);
    }

    // The match is back at the saved frame: messages, advantage exchanges
    // and technique sequences (the Ledgedash HUD's last ledgedash too) of the
    // timeline left behind go; frame advance and the percent locks stay.
    void savestateLoaded()
    {
        resetMatchTrackers();
        main::extraDiReset();
        main::extraComboReset();
        main::extraHeatmapReset();
        main::extraAdaptiveReset();
        main::extraScenarioCall(main::kScenarioSavestateLoaded);
        main::extraOlimarAction(main::kOlimarSavestateLoaded, 0u, 0u);
        main::extraCharacterLab();
        main::extraStageOptionsSavestateLoaded();
        game::reapplyFrozen();
        display::savestateLoaded();
    }

    void attach(bool replaySession)
    {
#ifdef __MWERKS__
        if (detail::s_net == NULL)
        {
            detail::s_net = static_cast<LabNet*>(game::allocNetworkZero(static_cast<u32>(sizeof(LabNet))));
        }
        if (detail::s_net == NULL)
        {
            return;
        }
#else
        memset(detail::s_net, 0, sizeof(*detail::s_net));
#endif
        LabNet& net = *detail::s_net;
        net.st.owner = -1;
        net.st.pausePort = -1;
        net.prevRan = true;
        net.menuFresh = true;
        net.vsReadOnly = !game::trainingGameMode();
        net.comboResetGen = ui::menuScratch()[ui::kComboResetScratchOffset];
        game::trackerAttach();
#ifdef __MWERKS__
        game::advantageAttach();
#endif
        game::advantageReset(detail::onAdvantage);
        game::techniquesAttach();
        game::techniquesReset(detail::onTechnique);
        game::setFrameListener(detail::onTrackerFrame);
        gfx::textAttach();
        osd::attach();
        osdSettingsChanged();
        if (!net.vsReadOnly || replaySession || game::replaySession())
        {
            display::attach();
            net.displayAttached = true;
        }
        bool wide = game::widescreen();
        gfx::setWidescreen(wide);
        if (!net.vsReadOnly)
        {
            TM_LOG("lab: screen %s; frame advance %s, overlay %s\n", wide ? "16:9" : "4:3",
                   settings().general.frameAdvance ? "on" : "off", settings().display.debugOverlay ? "on" : "off");
#if defined(__MWERKS__) && TM_TEST_TELEMETRY
            TM_LOG("lab: menu pointers def %08x state %08x\n", reinterpret_cast<u32>(&ui::labMenu()),
                   reinterpret_cast<u32>(&net.menu));
#endif
        }
    }

    void detach()
    {
        ui::setMenuScope(NULL);
        ui::resetLabMenuLayout();
        if (detail::s_net == NULL)
        {
            return;
        }
        LabNet& net = *detail::s_net;
        bool ro = net.vsReadOnly;
        if (net.displayAttached)
        {
            display::detach();
            net.displayAttached = false;
        }
        osd::detach();
        gfx::textDetach();
        game::techniquesDetach();
#ifdef __MWERKS__
        game::advantageDetach();
#endif
        game::trackerDetach();
        if (ro)
        {
            net.vsReadOnly = false;
#ifdef __MWERKS__
            game::freeNetworkSlot(reinterpret_cast<void**>(&detail::s_net));
#endif
            return;
        }
        game::setFrozen(false);
        game::setGameplayPaused(false);
        game::setCameraPaused(false);
        TM_LOG("lab: pad callbacks: system %u, game %u (%u while stopped), frame-advance steps %u\n", net.systemCalls,
               net.gameCalls, net.frozenGameCalls, net.advancedSteps);
#ifdef __MWERKS__
        game::freeNetworkSlot(reinterpret_cast<void**>(&detail::s_net));
#endif
    }

    char g_resetLabel[12];
    char g_diPickLabel[16] = "C-Stick / A";

#ifdef __MWERKS__
#pragma force_active on
#endif
#pragma dont_inline on
    void detail::clearMenuConfirm()
    {
        g_resetLabel[0] = 0;
        record::clearDeleteConfirm();
        ui::pages::clearResetDataConfirm();
        const ui::MenuScope* sc = ui::menuScope();
        if (sc != NULL && sc->clearCustomConfirm != NULL)
        {
            sc->clearCustomConfirm();
        }
    }

    // labelKind: 0 = "C-Stick / A", 1 = "Aiming...", 2 = "Locked".
    void detail::setDiPickState(MatchPadState& st, bool active, int labelKind)
    {
        st.diPickActive = active;
        ui::menuScratch()[ui::kDiPickActiveScratchOffset] = active ? 1 : 0;
        strcpy(g_diPickLabel, labelKind == 2 ? "Locked" : (labelKind == 1 ? "Aiming..." : "C-Stick / A"));
    }

    void detail::latchReleaseWaits()
    {
        MatchPadState& st = detail::s_net->st;
        for (int i = 0; i < kPorts; i++)
        {
            st.releaseMask[i] = st.sys[i].held;
        }
        st.stickWaitMask = 0xFF;
        st.stickWaitTicks = kStickWaitMax;
        st.cStickWaitMask = 0xFF;
        st.cStickWaitTicks = kStickWaitMax;
    }
#pragma dont_inline reset

    bool menuOpen()
    {
        return detail::s_net != NULL && detail::s_net->st.open;
    }

    void latchButtonsUntilReleased(const gfPadStatus* pads)
    {
        if (detail::s_net == NULL || pads == NULL)
        {
            return;
        }
        MatchPadState& st = detail::s_net->st;
        for (int i = 0; i < kPorts; i++)
        {
            if (game::padConnectedInMatch(i, pads[i]))
            {
                st.releaseMask[i] |= pads[i].m_buttonsCurrentFrame.bits;
            }
        }
    }

    void latchResetActionGuard(int port, bool includeMoveAndShield)
    {
        if (detail::s_net == NULL)
        {
            return;
        }
        MatchPadState& st = detail::s_net->st;
        int first = (port >= 0 && port < kPorts) ? port : 0;
        int last = (port >= 0 && port < kPorts) ? (port + 1) : kPorts;
        for (int i = first; i < last; i++)
        {
            if (!st.sys[i].connected)
            {
                continue;
            }
            u32 actMask = game::resetActionButtonsMask(st.sys[i].controllerType);
            if (includeMoveAndShield)
            {
                actMask |= game::resetShieldButtonsMask(st.sys[i].controllerType);
                if (stickOutsideDeadZone(st.sys[i].stickX, st.sys[i].stickY))
                {
                    st.stickWaitMask |= static_cast<u8>(1u << i);
                    st.stickWaitTicks = kStickWaitMax;
                }
            }
            st.releaseMask[i] |= (st.sys[i].held & actMask);
            if (stickOutsideDeadZone(st.sys[i].cStickX, st.sys[i].cStickY))
            {
                st.cStickWaitMask |= static_cast<u8>(1u << i);
                st.cStickWaitTicks = kCStickWaitMax;
            }
        }
    }

    void clearResetStickGuard(int port)
    {
        if (detail::s_net == NULL || port < 0 || port >= kPorts)
        {
            return;
        }
        u8 mask = static_cast<u8>(~(1u << port));
        detail::s_net->st.stickWaitMask &= mask;
        detail::s_net->st.cStickWaitMask &= mask;
    }

    void closeMenu()
    {
        if (detail::s_net == NULL || !detail::s_net->st.open)
        {
            return;
        }
        main::extraCredits(main::kCreditsForceClose);
        main::extraFighterSwapGrid(main::kSwapGridForceClose, NULL);
        MatchPadState& st = detail::s_net->st;
        st.open = false;
        if (!detail::s_net->menuFresh)
        {
            ui::menuEnsurePaneFocus(ui::labMenu(), detail::s_net->menu);
        }
        if (st.diPickActive)
        {
            cpu::CpuTables& t = settings().cpuTables;
            t.customDiX = st.diPickSavedX;
            t.customDiY = st.diPickSavedY;
        }
        detail::setDiPickState(st, false);
        detail::clearMenuConfirm();
        detail::latchReleaseWaits();
        TM_LOG("lab: menu closed\n");
        ui::menuAnim(false);
        storage::settingsMenuClosed();
    }

    void resetMenuState()
    {
        if (detail::s_net == NULL)
        {
            return;
        }
        detail::s_net->menuFresh = true;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void applyPercent(int side)
    {
        u16 percent = main::percentSetting(side);
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (refs[i].cpu == (side == main::kSideCpu))
            {
                game::setDamage(refs[i], percent);
                TM_LOG("lab: %s percent %d applied to entry %x (P%d), damage now %.1f\n",
                       side == main::kSideCpu ? "CPU" : "Player", percent, refs[i].entryId, refs[i].playerNo + 1,
                       game::damage(refs[i]));
            }
        }
    }

    void osdSettingsChanged()
    {
        const main::OsdSettings& o = settings().osd;
        game::advantageSetTolerance(1);
        osd::setPosition(o.position);
    }

    void toggleDiStickPicker()
    {
        if (detail::s_net == NULL)
        {
            return;
        }
        MatchPadState& st = detail::s_net->st;
        if (!st.diPickActive)
        {
            const cpu::CpuTables& t = settings().cpuTables;
            st.diPickSavedX = t.customDiX;
            st.diPickSavedY = t.customDiY;
            detail::setDiPickState(st, true, 1);
        }
        else
        {
            detail::setDiPickState(st, false, 0);
        }
    }

    void resetAllPressed()
    {
        if (g_resetLabel[0] == 0)
        {
            strcpy(g_resetLabel, "A: Confirm");
            return;
        }
        g_resetLabel[0] = 0;
        resetLabSettings();
    }

#pragma dont_inline on
    void resetLabSettings()
    {
        main::resetSettings();
        storage::settingsReset();
        if (cpu::moveCpuActive())
        {
            cpu::moveCpuToggle();
        }
        if (cpu::freezeCpuActive())
        {
            cpu::freezeCpuToggle();
        }
        detail::onSettingsUpgraded();
        main::extraScenarioCall(main::kScenarioSettingsReset);
        if (detail::s_net != NULL)
        {
            memset(detail::s_net->playerShieldHit, 0, sizeof(detail::s_net->playerShieldHit));
        }
        TM_LOG("lab: settings reset to the defaults\n");
    }
#pragma dont_inline reset

    void openTrainingMenu()
    {
        if (detail::s_net == NULL || (ui::menuScope() != NULL && ui::menuScope()->hideBrawlTraining))
        {
            return;
        }
        MatchPadState& st = detail::s_net->st;
        bool start = st.openStart;
        int port = st.owner;
        if (static_cast<u32>(port) >= kPorts || !st.sys[port].connected)
        {
            int hp = game::primaryHumanPort();
            if (static_cast<u32>(hp) < kPorts && st.sys[hp].connected)
            {
                port = hp;
            }
        }
        closeMenu();
        if (start && static_cast<u32>(port) < kPorts)
        {
            st.startState = kStartInject;
            st.startPort = static_cast<u8>(port);
            st.startTimer = kStartWindow;
            st.startInjectedSystem = false;
            st.pausePort = static_cast<s8>(port);
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void openStudyModal(u32 kind)
    {
        u8 ct = detail::s_net != NULL ? detail::s_net->menu.controllerType : 0u;
        main::extraCredits(main::kCreditsOpen | (static_cast<u32>(ct) << 8) | (kind << 16));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void openCreditsModal()
    {
        openStudyModal(0u);
    }

    bool creditsModalAvailable()
    {
        return main::extraCredits(main::kCreditsAvailable) != 0u;
    }

    void openMoveKbModal()
    {
        openStudyModal(1u);
    }

    void openAttackEditorModal()
    {
        openStudyModal(2u);
    }

    void openShareCodeModal()
    {
        openStudyModal(3u);
    }

    void openTechGuideModal()
    {
        openStudyModal(4u);
    }

    void openWarmupModal()
    {
        openStudyModal(5u);
    }

    bool studyModalAvailable()
    {
        return main::extraCredits(main::kCreditsAvailable | (1u << 16)) != 0u;
    }

    void labGiveItemPressed()
    {
        main::extraScenarioCall(main::kScenarioLabGiveItem);
        closeMenu();
    }

    void labClearItemsPressed()
    {
        main::extraScenarioCall(main::kScenarioLabClearItems);
        storage::notice(storage::kNoticeOk, "Spawned items cleared");
    }

    void exitMatch()
    {
        closeMenu();
        game::EndResult how = game::endTrainingMatch();
        if (detail::s_net != NULL)
        {
            MatchPadState& st = detail::s_net->st;
            st.exiting = how != game::kEndRefused;
            if (st.exiting)
            {
                st.startState = kStartIdle;
                st.catchUp = 0;
            }
        }
        TM_LOG("lab: exit: %s\n", how == game::kEndFromPause ? "Training's end of match started, its pause closed"
                                  : how == game::kEndByWait ? "Training's end of match started, no pause"
                                                            : "refused (no running Training match, or it is ending)");
    }
}
}
