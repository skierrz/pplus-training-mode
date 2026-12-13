#include "extra/hud_draw.h"

#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "main/display/input_display.h"
#include "main/game/fighters.h"
#include "main/game/pad_inmatch.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/style.h"
#include "shared/drill_session.h"

namespace tm {
namespace extra {
#ifndef __MWERKS__
    static const char* hudNthStr(const char* p, int idx)
    {
        while (idx > 0)
        {
            while (*p++ != '\0') {}
            idx--;
        }
        return p;
    }
#endif

    static u8 resolveHintControllerType(u8 controllerType)
    {
        if (controllerType != 0xFFu)
        {
            return controllerType;
        }
        game::FighterRef hmn;
        int port = -1;
        if (game::findFighter(false, hmn))
        {
            port = game::playerPort(hmn.playerNo);
            if (port < 0 || port >= display::kPortPads)
            {
                port = hmn.playerNo;
            }
        }
        display::ViewerPad pad;
        if (port >= 0 && display::inputViewerPad(port, pad) && pad.connected != 0)
        {
            return pad.controllerType;
        }
        for (int p = 0; p < display::kPortPads; p++)
        {
            if (display::inputViewerPad(p, pad) && pad.connected != 0)
            {
                return pad.controllerType;
            }
        }
        return static_cast<u8>(game::kPadTypeGcc);
    }

    static const char* adaptShortcutHintForController(const char* base, u8 ct)
    {
        if (base == NULL || (ct != game::kPadTypeWiimote && ct != game::kPadTypeNunchuk))
        {
            return base;
        }
        static char s_buf[80];
        u32 w = 0u;
        for (const char* p = base; *p != '\0' && w + 4u < sizeof(s_buf);)
        {
            if (p[0] == 'L' && p[1] == '+' && p[2] == 'D' && p[3] == '-')
            {
                s_buf[w++] = (ct == game::kPadTypeWiimote) ? '-' : 'C';
                s_buf[w++] = '+';
                s_buf[w++] = 'D';
                s_buf[w++] = '-';
                p += 4;
                continue;
            }
            if (ct == game::kPadTypeWiimote && p[0] == 'D' && p[1] == '-'
                && (p == base || p[-1] == ' '))
            {
                s_buf[w++] = '-';
                s_buf[w++] = '+';
                s_buf[w++] = 'D';
                s_buf[w++] = '-';
                p += 2;
                continue;
            }
            s_buf[w++] = *p++;
        }
        s_buf[w] = '\0';
        return s_buf;
    }

    const char* shortcutHintLabel(u8 activeDrill, u8 activeScenario, u8 shieldRole, bool dpadDownIsFa,
                                  u8 controllerType)
    {
#ifndef __MWERKS__
        static const char kHints[] =
            "D-Left: Reset\0"                                          // 0
            "D-Left: Reset  -  D-Down: Place CPU\0"                    // 1
            "D-Left/Right: Snap Ledge\0"                               // 2
            "L+D-Pad: CPU %\0"                                         // 3
            "L+D-Pad: CPU %  -  D-Down: Place CPU\0"                   // 4
            "D-Up: Plat  -  D-Right: Pin Spot  -  D-Left: Reset\0"     // 5
            "D-Up/Dn: Plat  -  D-Right: Pin Spot  -  D-Left: Reset\0"  // 6
            "D-Up: Platform  -  D-Left/Right: Spacing\0"               // 7
            "D-Left/Right: Spacing\0"                                  // 8
            "D-Left/Right: Edge Dist\0"                                // 9
            "D-Left: Reset\0"                                          // 10
            "L+D-Left: Reset\0"                                        // 11
            "L+D-Up: Focus  -  D-Right: Give Item\0"                   // 12
            "D-Left: Reset  -  D-Right: Save Spot";                    // 13
#endif
        int idx = -1;
        if (activeDrill != 0)
        {
            if (activeDrill == drills::kDrillLCancel || activeDrill == drills::kDrillFloatDjc)
            {
                idx = dpadDownIsFa ? 0 : 1;
            }
            else if (activeDrill == drills::kDrillLedgedash)
            {
                idx = 2;
            }
            else if (activeDrill == drills::kDrillFootstool)
            {
                idx = 11;
            }
            else if (activeDrill == drills::kDrillItemTraining)
            {
                idx = 12;
            }
            else if (activeDrill == drills::kDrillCharTraining)
            {
                idx = 10;
            }
            else
            {
                idx = 0;
            }
        }
        else if (activeScenario == ui::pages::kPresetComboLab) idx = dpadDownIsFa ? 3 : 4;
        else if (activeScenario == ui::pages::kPresetTechchase) idx = (shieldRole == 1) ? 10 : (dpadDownIsFa ? 5 : 6);
        else if (activeScenario == ui::pages::kPresetShieldDrop) idx = 7;
        else if (activeScenario == ui::pages::kPresetLedgetech
                 || (activeScenario == ui::pages::kPresetShieldPressure && shieldRole == 1)) idx = 8;
        else if (activeScenario == ui::pages::kPresetSlideOff) idx = 9;
        else if (activeScenario == ui::pages::kPresetEdgeguard) idx = (shieldRole == 1) ? 10 : 13;
        else if (activeScenario > ui::pages::kPresetEdgeguard && activeScenario <= ui::pages::kPresetCrouchCancel) idx = 10;
        if (idx < 0)
        {
            return NULL;
        }
#ifdef __MWERKS__
        const char* base = extraString(kExtraStrHudHints, static_cast<u8>(idx));
#else
        const char* base = hudNthStr(kHints, idx);
#endif
        return adaptShortcutHintForController(base, resolveHintControllerType(controllerType));
    }

    void drawShortcutHint(const char* text, u16 framesLeft, bool wide)
    {
        if (text == NULL || text[0] == '\0' || framesLeft == 0)
        {
            return;
        }
        float alpha = 0.88f;
        if (framesLeft > kShortcutHintFrames - 6)
        {
            float t = i2f(kShortcutHintFrames - framesLeft + 1) / 6.0f;
            alpha *= ui::style::easeOutCubic(t);
        }
        else if (framesLeft < 24)
        {
            float u = i2f(framesLeft) / 24.0f;
            alpha *= u * u;
        }
        if (alpha <= 0.01f)
        {
            return;
        }
        drawOutlinedCapCenter(320.0f, 78.0f, text, kHudTextPrimary, 8.5f, 420.0f * ui::layout::xsOf(wide), alpha);
    }
}
}
