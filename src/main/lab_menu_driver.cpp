#include "main/lab_internal.h"

#include <string.h>
#include <gf/gf_pad_status.h>

#include "main/cpu/options.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/game/pad_inmatch.h"
#include "main/record/record.h"
#include "main/settings.h"
#include "main/storage/settings_file.h"
#include "main/ui/lab_menu.h"
#include "main/ui/menu.h"
#include "main/ui/osd.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/olimar.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/style.h"
#include "shared/game/menu_sound.h"
#include "shared/game/stick.h"
#include "shared/log.h"

namespace tm {
namespace lab {
    using main::settings;

#pragma dont_inline on
    static int repeat(Repeat& r, bool down, bool fast)
    {
        if (!down)
        {
            r.held = 0;
            return 0;
        }
        r.held++;
        int after = r.held - 1;
        if (after == 0)
        {
            return 1;
        }
        if (fast)
        {
            return after % ui::style::kRepeatFast == 0;
        }
        return after >= ui::style::kRepeatStart && (after - ui::style::kRepeatStart) % ui::style::kRepeatEvery == 0;
    }

#pragma dont_inline reset

    static void syncUnlockedPercents()
    {
        u8 preset = detail::activeScenarioPreset();
        u8 drill = main::extraLoaded() ? ui::pages::practiceMenuState()->activeDrill : 0;
        if (!shouldSyncUnlockedPercentsOnOpen(settings().comboTrainer.enabled, preset, drill))
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        bool cpuStandby = main::extraCpuInStandby();
        bool synced[main::kSideCount] = {false, false};
        for (int i = 0; i < n; i++)
        {
            if (refs[i].cpu && cpuStandby)
            {
                continue;
            }
            int side = refs[i].cpu ? main::kSideCpu : main::kSideHuman;
            if (synced[side])
            {
                continue;
            }
            u16& dst = side == main::kSideHuman ? settings().general.playerPercent : settings().cpu.percent;
            syncUnlockedPercentValue(dst, main::lockSetting(side), game::damage(refs[i]));
            synced[side] = true;
        }
    }

    static bool applyStickToCustomDi(float sx, float sy, bool allowNeutral)
    {
        cpu::CpuTables& t = settings().cpuTables;
        return stickToCustomDi(sx, sy, allowNeutral, t.customDiX, t.customDiY);
    }

#pragma dont_inline on
    static void clearMenuConfirm()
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

    static void clearCatHold(MatchPadState& st)
    {
        st.nextCatHold = 0;
        st.nextCatUsedFast = false;
    }

    // labelKind: 0 = "C-Stick / A", 1 = "Aiming...", 2 = "Locked".
    static void setDiPickState(MatchPadState& st, bool active, int labelKind = 0)
    {
        st.diPickActive = active;
        ui::menuScratch()[ui::kDiPickActiveScratchOffset] = active ? 1 : 0;
        strcpy(g_diPickLabel, labelKind == 2 ? "Locked" : (labelKind == 1 ? "Aiming..." : "C-Stick / A"));
    }

    void detail::openMenu(int port, bool start)
    {
#ifdef __MWERKS__
        if (!main::extraLoaded() || !ui::pages::pageStringsReady())
        {
            return;
        }
#endif
        const ui::MenuDef& menuDef = ui::labMenu();
        if (menuDef.pageCount == 0 || menuDef.pages == NULL || menuDef.pages[0] == NULL
            || menuDef.pages[0]->options == NULL)
        {
            return;
        }
        LabNet& net = *detail::s_net;
        MatchPadState& st = net.st;
        st.open = true;
        st.diCstickLocked = false;
        setDiPickState(st, false);
        syncUnlockedPercents();
        clearMenuConfirm();
        st.openStart = start;
        st.owner = port;
        st.nextCatHold = 0;
        st.nextCatUsedFast = false;
        if (!net.vsReadOnly)
        {
            u8 cnt = static_cast<u8>((settings().osdPresets.flags & main::kOsdFlagOnboardMask)
                                     >> main::kOsdFlagOnboardShift);
            if (cnt < main::kOsdOnboardGraduated)
            {
                cnt++;
                settings().osdPresets.flags = static_cast<u8>(
                    (settings().osdPresets.flags & ~main::kOsdFlagOnboardMask)
                    | (cnt << main::kOsdFlagOnboardShift));
            }
        }
        bool stopRow = ui::syncStopEscapeRow();
        if (net.menuFresh)
        {
            ui::menuReset(ui::labMenu(), net.menu);
            net.menuFresh = false;
        }
        else
        {
            ui::menuEnsurePaneFocus(ui::labMenu(), net.menu);
        }
        if (stopRow && !net.vsReadOnly)
        {
            net.menu.depth = 0;
            net.menu.category = 0;
            net.menu.committedCategory = 0;
            net.menu.railCursor = 0;
            net.menu.railFocus = false;
            net.menu.stack[0] = ui::pages::P_GENERAL;
            net.menu.cursor[ui::pages::P_GENERAL] = 0;
            net.menu.scroll[ui::pages::P_GENERAL] = 0;
        }
        net.menu.openStart = start;
        net.menu.controllerType = st.sys[port].controllerType;
        memset(st.repeat, 0, sizeof(st.repeat));
        memset(st.cRepeat, 0, sizeof(st.cRepeat));
        main::extraFighterSwapGrid(main::kSwapGridForceClose, NULL);
        int shown = ui::currentPage(net.menu);
        if (shown == ui::pages::P_OLIMAR)
        {
            ui::pages::olimarSyncFromSettings();
        }
        TM_LOG("lab: menu opened by port %d (%s) on page %d (%s) row %d, depth %d, main row %d, rail %d\n", port + 1,
               start ? "Start" : "Z in pause", shown, ui::labMenu().pages[shown]->title, net.menu.cursor[shown],
               net.menu.depth, net.menu.railFocus ? net.menu.railCursor : net.menu.category, net.menu.railFocus ? 1 : 0);
        ui::menuAnim(true);
        ui::menuSound(game::kSoundOpen);
    }

    void detail::latchReleaseWaits()
    {
        MatchPadState& st = detail::s_net->st;
        for (int i = 0; i < kPorts; i++)
        {
            st.releaseMask[i] = st.sys[i].held;
        }
        st.stickWaitMask = 0xFF;
        st.stickWaitTicks = 60u;
    }

    static void closeByButton()
    {
        ui::menuSound(game::kSoundClose);
        closeMenu();
    }
#pragma dont_inline reset

    // Also called from the extra module (fighter_swap, drill_hud): keep exported.
#pragma force_active on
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

    void latchResetActionGuard(int port)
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
            st.releaseMask[i] |= (st.sys[i].held & actMask);
            if (st.sys[i].cStickX > kStickDeadZone || st.sys[i].cStickX < -kStickDeadZone
                || st.sys[i].cStickY > kStickDeadZone || st.sys[i].cStickY < -kStickDeadZone)
            {
                st.cStickWaitMask |= static_cast<u8>(1u << i);
                st.cStickWaitTicks = kStickWaitMax;
            }
        }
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
        setDiPickState(st, false);
        clearMenuConfirm();
        // Whatever is still held when the menu closes stays hidden until it
        // is let go, so it neither moves Training's menu nor the fighters.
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
        // Defer ui::menuReset() until the next openMenu() so curated modes
        // installed during extra::attach() evaluate row gates after
        // main::extraLoaded() is true and stage/fighter state is live.
        detail::s_net->menuFresh = true;
    }
#pragma force_active reset

    void detail::runMenu()
    {
        LabNet& net = *detail::s_net;
        MatchPadState& st = net.st;
        if (main::extraCredits(main::kCreditsStep,
                               (static_cast<u32>(st.owner) < kPorts && st.sys[st.owner].connected)
                                   ? &st.sys[st.owner]
                                   : NULL)
            != 0u)
        {
            clearCatHold(st);
            return;
        }
        if (st.openStart && detail::firstPadPort(st.sys, 0) >= 0)
        {
            TM_LOG("lab: menu closed with Start\n");
            closeByButton();
            return;
        }
        if (static_cast<u32>(st.owner) >= kPorts || !st.sys[st.owner].connected)
        {
            // Owner disconnected while open: let any connected port close in
            // Z-in-Pause mode (pauseLab/start/B) or take ownership on a fresh
            // press, without auto-closing on a transient 1-frame hot-swap.
            for (int i = 0; i < kPorts; i++)
            {
                u32 pressed = st.sys[i].pressed;
                if (pressed == 0)
                {
                    continue;
                }
                const game::InMatchPad& m = game::inMatchPad(st.sys[i].controllerType);
                if (!st.openStart && (pressed & (m.pauseLab | m.start | kButtonB)) != 0)
                {
                    closeByButton();
                }
                else
                {
                    st.owner = static_cast<s8>(i);
                    st.nextCatHold = 0;
                    st.nextCatUsedFast = false;
                }
                return;
            }
            return;
        }
        const Raw& in = st.sys[st.owner];
        net.menu.controllerType = in.controllerType;
        const game::InMatchPad& map = game::inMatchPad(in.controllerType);
        main::Settings& cfg = settings();
        // Gate C-Stick live Custom DI aiming strictly to the highlighted Pick DI Angle row
        // (supports both P_CPU and Combo Lab Tab 0 without stealing C-Stick scroll elsewhere).
        const ui::MenuDef& mdef = ui::labMenu();
        u8 curPg = ui::currentPage(net.menu);
        bool onPickDiRow = false;
        if (!net.menu.railFocus && curPg < mdef.pageCount && mdef.pages[curPg] != NULL)
        {
            const ui::Page& pg = *mdef.pages[curPg];
            u8 curRow = net.menu.cursor[curPg];
            const ui::Page* cpuPg = ui::pages::kPages[ui::pages::P_CPU];
            if (curRow < pg.count && pg.options[curRow].onChange != NULL
                && (pg.options[curRow].onChange == lab::toggleDiStickPicker
                    || (cpuPg != NULL && cpuPg->options != NULL && cpuPg->count > 5
                        && pg.options[curRow].onChange == cpuPg->options[5].onChange)))
            {
                onPickDiRow = true;
            }
        }
        bool onCustomDi = onPickDiRow && cfg.cpu.options.control == cpu::kControlLab
                          && cfg.cpu.options.tdi == cpu::kTdiCustom;
        bool swapGridOpen = (!net.menu.railFocus && curPg == ui::pages::P_FIGHTER_SWAP
                             && ui::pages::fighterSwapMenuState()->gridOpen != 0);
        // Z in Pause closes back to Brawl Pause; Start -> Z fires unified curated
        // Quick-Retry (kSoundConfirm) when bound; unbound in General Lab; swallowed
        // while Fighter Swap Mini-CSS Grid or DI Picker modal is active.
        if ((in.pressed & map.pauseLab) != 0 && !swapGridOpen && !st.diPickActive)
        {
            const ui::MenuScope* sc = ui::menuScope();
            if (st.openStart)
            {
                if (sc != NULL && sc->onZAction != NULL)
                {
                    ui::menuSound(game::kSoundConfirm);
                    closeMenu();
                    sc->onZAction();
                    return;
                }
            }
            else
            {
                ui::menuSound(game::kSoundClose);
                openTrainingMenu();
                return;
            }
        }
        // Live 2D stick capture for Pick DI Angle:
        // Control-Stick modal fallback when A is pressed, plus non-modal C-Stick live aiming.
        if (st.diPickActive)
        {
            if (!onCustomDi)
            {
                setDiPickState(st, false);
            }
            else
            {
                float sx = 0.0f, sy = 0.0f;
                if (in.controllerType == game::kPadTypeWiimote)
                {
                    sx = ((in.held & kDpadRight) ? 1.0f : 0.0f) - ((in.held & kDpadLeft) ? 1.0f : 0.0f);
                    sy = ((in.held & kDpadUp) ? 1.0f : 0.0f) - ((in.held & kDpadDown) ? 1.0f : 0.0f);
                    if (sx != 0.0f && sy != 0.0f)
                    {
                        sx *= 0.70710678f;
                        sy *= 0.70710678f;
                    }
                }
                else
                {
                    game::mainStick(in.stickX, in.stickY, &sx, &sy);
                }
                applyStickToCustomDi(sx, sy, true);
                bool pressA = (in.pressed & kButtonA) != 0;
                if (pressA || (in.pressed & kButtonB) != 0)
                {
                    if (!pressA)
                    {
                        cfg.cpuTables.customDiX = st.diPickSavedX;
                        cfg.cpuTables.customDiY = st.diPickSavedY;
                    }
                    setDiPickState(st, false, pressA ? 2 : 0);
                    ui::menuSound(pressA ? game::kSoundConfirm : game::kSoundMove);
                }
                clearCatHold(st);
                return;
            }
        }
        else if (onCustomDi)
        {
            float cx = 0.0f, cy = 0.0f;
            game::cStick(in.cStickX, in.cStickY, &cx, &cy);
            s8 aimX = cfg.cpuTables.customDiX;
            s8 aimY = cfg.cpuTables.customDiY;
            const char* lbl = NULL;
            bool soundLock = false;
            if (stickToCustomDi(cx, cy, false, aimX, aimY))
            {
                int dx = aimX - st.diCstickLockX;
                int dy = aimY - st.diCstickLockY;
                if (st.diCstickLocked && dx * dx + dy * dy <= 100)
                {
                    lbl = "Locked";
                }
                else
                {
                    st.diCstickLocked = false;
                    cfg.cpuTables.customDiX = aimX;
                    cfg.cpuTables.customDiY = aimY;
                    lbl = "Aiming...";
                    if ((in.pressed & kButtonA) != 0)
                    {
                        st.diCstickLocked = true;
                        st.diCstickLockX = aimX;
                        st.diCstickLockY = aimY;
                        lbl = "Locked";
                        soundLock = true;
                    }
                }
            }
            else
            {
                st.diCstickLocked = false;
                if (strcmp(g_diPickLabel, "Aiming...") == 0)
                {
                    lbl = "C-Stick / A";
                }
            }
            if (lbl != NULL)
            {
                strcpy(g_diPickLabel, lbl);
            }
            if (soundLock)
            {
                ui::menuSound(game::kSoundConfirm);
                return;
            }
        }
        else
        {
            st.diCstickLocked = false;
        }
        if (!net.menu.railFocus && curPg == ui::pages::P_FIGHTER_SWAP)
        {
            if (swapGridOpen)
            {
                clearCatHold(st);
                u32 res = main::extraFighterSwapGrid(main::kSwapGridStep, &in);
                if (res == 2u)
                {
                    net.menu.cursor[ui::pages::P_FIGHTER_SWAP] = 4u; // Solo: snap directly to Apply Swap
                }
                return;
            }
            if ((in.pressed & kButtonA) != 0)
            {
                u8 row = net.menu.cursor[ui::pages::P_FIGHTER_SWAP];
                if ((row == 0 || row == 2)
                    && main::extraFighterSwapGrid(row == 0 ? main::kSwapGridOpenP1 : main::kSwapGridOpenCpu, NULL) != 0u)
                {
                    clearCatHold(st);
                    return;
                }
            }
        }
        ui::MenuInput mi;
        bool up = (in.held & kDpadUp) || in.stickY > kStickDeadZone;
        bool down = (in.held & kDpadDown) || in.stickY < -kStickDeadZone;
        bool left = (in.held & kDpadLeft) || in.stickX < -kStickDeadZone;
        bool right = (in.held & kDpadRight) || in.stickX > kStickDeadZone;
        bool anyDir = up || down || left || right;
        bool fast = (in.held & map.fastRepeat) != 0
                    || game::analogTriggerHeld(in.controllerType, in.rAnalog);
        bool tabsLayout = (cfg.controls.menuStyle == main::kMenuStyleTabs);
        mi.up = repeat(st.repeat[0], up && !down, fast);
        mi.down = repeat(st.repeat[1], down && !up, fast);
        mi.left = repeat(st.repeat[2], left && !right, fast);
        mi.right = repeat(st.repeat[3], right && !left, fast);
        mi.a = (in.pressed & kButtonA) != 0;
        mi.b = (in.pressed & kButtonB) != 0;
        mi.prevCat = tabsLayout && (in.pressed & map.prevCat) != 0;
        mi.nextCat = false;
        mi.upHeld = up && !down;
        mi.downHeld = down && !up;
        mi.fastStep = fast;
        bool cUp = !onCustomDi && in.cStickY > kStickDeadZone;
        bool cDown = !onCustomDi && in.cStickY < -kStickDeadZone;
        int pUp = repeat(st.cRepeat[0], cUp && !cDown, false);
        int pDown = repeat(st.cRepeat[1], cDown && !cUp, false);
        mi.pageStep = static_cast<s8>(pDown - pUp);
        if (tabsLayout && map.nextCat != 0)
        {
            if ((map.nextCat & map.fastRepeat) == 0)
            {
                mi.nextCat = (in.pressed & map.nextCat) != 0;
                st.nextCatHold = 0;
                st.nextCatUsedFast = false;
            }
            else
            {
                bool nextHeld = (in.held & map.nextCat) != 0;
                if (nextHeld)
                {
                    if (st.nextCatHold == 0)
                    {
                        if ((in.pressed & map.nextCat) != 0)
                        {
                            st.nextCatHold = 1;
                            st.nextCatUsedFast = anyDir || mi.prevCat;
                        }
                    }
                    else
                    {
                        if (anyDir || mi.prevCat)
                        {
                            st.nextCatUsedFast = true;
                        }
                        if (st.nextCatHold < 255)
                        {
                            st.nextCatHold++;
                        }
                    }
                }
                else if (st.nextCatHold > 0)
                {
                    if (!st.nextCatUsedFast && st.nextCatHold <= ui::style::kRepeatStart)
                    {
                        mi.nextCat = true;
                    }
                    st.nextCatHold = 0;
                    st.nextCatUsedFast = false;
                }
            }
        }
        else
        {
            st.nextCatHold = 0;
            st.nextCatUsedFast = false;
        }
        // B on the left rail closes the menu in both Start and Pause modes;
        // on Top Tabs depth 0, B closes in Pause mode (Start closes in Start mode).
        int prevPage = ui::currentPage(net.menu);
        u8 prevCur = net.menu.cursor[prevPage];
        bool prevRail = net.menu.railFocus;
        u8 prevRailCur = net.menu.railCursor;
        if (!ui::menuStep(ui::labMenu(), net.menu, mi) && (!st.openStart || prevRail))
        {
            closeByButton();
            return;
        }
        int nextPage = ui::currentPage(net.menu);
        if (nextPage != prevPage || net.menu.cursor[nextPage] != prevCur || net.menu.railFocus != prevRail
            || net.menu.railCursor != prevRailCur)
        {
            clearMenuConfirm();
        }
    }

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
        // Advantage Tolerance menu row is removed; always enforce silent 1f default.
        game::advantageSetTolerance(1);
        osd::setPosition(o.position);
    }

    char g_resetLabel[12];
    char g_diPickLabel[16] = "C-Stick / A";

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
            setDiPickState(st, true, 1);
        }
        else
        {
            setDiPickState(st, false, 0);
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
            // Hand the game one Start press so Training's pause opens.
            st.startState = kStartInject;
            st.startPort = static_cast<u8>(port);
            st.startTimer = kStartWindow;
            st.startInjectedSystem = false;
            st.pausePort = static_cast<s8>(port);
        }
    }

    void openCreditsModal()
    {
        u8 ct = detail::s_net != NULL ? detail::s_net->menu.controllerType : 0u;
        main::extraCredits(main::kCreditsOpen | (static_cast<u32>(ct) << 8));
    }

    bool creditsModalAvailable()
    {
        return main::extraCredits(main::kCreditsAvailable) != 0u;
    }

    // Ends the match as Training's Finish does; what a match end must undo
    // runs at the module's detach: docs/internals.md, "Ending the match from
    // the lab".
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
