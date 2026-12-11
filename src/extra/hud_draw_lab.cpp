#include "extra/hud_draw.h"

#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "main/cpu/cpu_settings.h"
#include "main/display/display.h"
#include "main/game/freeze.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/style.h"

namespace tm {
namespace extra {
    static gfx::Rgba fadeRgba(gfx::Rgba c, float a)
    {
        return ui::style::scaleAlpha(c, a);
    }

    static bool cpuIsPassiveDefault(const cpu::CpuOptions& o)
    {
        bool defCounters = (o.counterGround == 0 || o.counterGround == 1)
                           && (o.counterAir == 0 || o.counterAir == 4)
                           && (o.counterShield == 0 || o.counterShield == 1);
        return o.control == cpu::kControlLab && o.behavior == cpu::kBehaviorStand
               && (o.tdi == cpu::kTdiRandom || o.tdi == cpu::kTdiNone)
               && o.adaptiveMode == cpu::kAdaptiveOff && o.sdiAmount == 0 && o.intangible == cpu::kIntangibleOff
               && o.infiniteShields != cpu::kShieldsOn && o.grabEscape == cpu::kMashNone
               && o.clatterEscape == cpu::kMashNone && o.controlledBy == 0 && o.multiReversal == 0 && defCounters;
    }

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

    static const char* cpuStatusLabel(const cpu::CpuOptions& o)
    {
        if (cpuIsPassiveDefault(o))
        {
            return NULL;
        }
#ifndef __MWERKS__
        static const char kCpuLbl[] =
            "CPU: Port 1\0"     // 0
            "CPU: Port 2\0"     // 1
            "CPU: Port 3\0"     // 2
            "CPU: Port 4\0"     // 3
            "CPU: Game AI\0"    // 4
            "CPU: Adaptive\0"   // 5
            "CPU: Tracking\0"   // 6
            "CPU: Shield/OoS\0" // 7
            "CPU: Shield\0"     // 8
            "CPU: P-Shield\0"   // 9
            "CPU: Crouch\0"     // 10
            "CPU: Jump\0"       // 11
            "CPU: Intang\0"     // 12
            "CPU: No KB\0"      // 13
            "CPU: Surv DI\0"    // 14
            "CPU: Combo DI\0"   // 15
            "CPU: Rand DI\0"    // 16
            "CPU: DI In\0"      // 17
            "CPU: DI Out\0"     // 18
            "CPU: Custom DI\0"  // 19
            "CPU: Counter\0"    // 20
            "CPU: SDI\0"        // 21
            "CPU: Mash\0"       // 22
            "CPU: Inf Shield\0" // 23
            "CPU: Stand";       // 24
#endif
        static const u8 kTdiLbl[cpu::kTdiCount] = {0, 17, 18, 14, 0, 15, 16, 18, 18, 19};
        int idx = 24;
        if (o.control == cpu::kControlTraining) idx = 4;
        else if (o.controlledBy != 0) idx = o.controlledBy <= 4 ? static_cast<int>(o.controlledBy - 1) : 0;
        else if (o.adaptiveMode == cpu::kAdaptiveActive) idx = 5;
        else if (o.adaptiveMode == cpu::kAdaptiveTrack) idx = 6;
        else if (o.behavior == cpu::kBehaviorShield) idx = o.counterShield != 0 ? 7 : 8;
        else if (o.behavior == cpu::kBehaviorPerfectShield) idx = 9;
        else if (o.behavior == cpu::kBehaviorCrouch) idx = 10;
        else if (o.behavior == cpu::kBehaviorJump) idx = 11;
        else if (o.intangible != cpu::kIntangibleOff) idx = o.intangible == cpu::kIntangiblePassThrough ? 12 : 13;
        else if (o.tdi < cpu::kTdiCount && kTdiLbl[o.tdi] != 0u) idx = kTdiLbl[o.tdi];
        else if ((o.counterGround != 0 && o.counterGround != 1) || (o.counterAir != 0 && o.counterAir != 4)
                 || (o.counterShield != 0 && o.counterShield != 1) || o.multiReversal != 0) idx = 20;
        else if (o.sdiAmount != 0) idx = 21;
        else if (o.grabEscape != cpu::kMashNone || o.clatterEscape != cpu::kMashNone) idx = 22;
        else if (o.infiniteShields == cpu::kShieldsOn) idx = 23;
        else if (o.tdi == cpu::kTdiRandom) idx = 16;
#ifdef __MWERKS__
        return extraString(kExtraStrHudCpu, static_cast<u8>(idx));
#else
        return hudNthStr(kCpuLbl, idx);
#endif
    }

    static u16 s_cpuTagTimer = 0;
    static const char* s_cpuTagLastLabel = NULL;
    static bool s_cpuTagWasMenu = false;

    void drawCpuStatusTag(const game::MatchState& match, bool menuOpen)
    {
        if (menuOpen)
        {
            s_cpuTagWasMenu = true;
            return;
        }
        if (!match.running || !match.training || match.paused || !display::hudShown()
            || ui::pages::scenarioMenuState()->preset != ui::pages::kPresetOff
            || gfx::lineHeight(0.5f) <= 0.0f)
        {
            s_cpuTagTimer = 0;
            s_cpuTagLastLabel = NULL;
            return;
        }
        const char* label = cpuStatusLabel(main::settings().cpu.options);
        if (label == NULL)
        {
            s_cpuTagTimer = 0;
            s_cpuTagLastLabel = NULL;
            s_cpuTagWasMenu = false;
            return;
        }
        if (s_cpuTagWasMenu || label != s_cpuTagLastLabel)
        {
            s_cpuTagTimer = 150u;
            s_cpuTagLastLabel = label;
            s_cpuTagWasMenu = false;
        }
        if (s_cpuTagTimer == 0u)
        {
            return;
        }
        float alpha = s_cpuTagTimer < 20u ? (i2f(s_cpuTagTimer) / 20.0f) : 1.0f;
        if (!game::frozen())
        {
            s_cpuTagTimer--;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        int cpuSlot = -1;
        for (int i = 0; i < n; i++)
        {
            if (display::cpuPlayer(refs[i]))
            {
                cpuSlot = refs[i].playerNo;
                break;
            }
        }
        if (cpuSlot < 0)
        {
            return;
        }
        bool wide = gfx::widescreen();
        float xs = ui::layout::xsOf(wide);
        ui::layout::Box b = ui::layout::cpuStatusTagBox(cpuSlot, wide);
        float bw = b.x1 - b.x0;
        float bh = b.y1 - b.y0;
        float cap = 9.0f;
        float sc = ui::style::scaleForCap(cap);
        float padX = 6.0f * xs;
        float maxW = bw - 2.0f * padX;
        float tw = gfx::textWidth(label, sc);
        float sx = (tw > maxW && tw > 0.0f) ? (sc * maxW / tw) : sc;
        float drawW = tw > maxW ? maxW : tw;
        float tx = (b.x0 + b.x1) * 0.5f - drawW * 0.5f;
        float ty = ui::style::textYForCap(b.y0 + (bh - cap) * 0.5f, sc);
        gfx::textShadow(tx, ty, label, fadeRgba(kHudTextPrimary, alpha), fadeRgba(0x000000E4u, alpha), sx, sc, xs,
                        1.0f);
    }
}
}
