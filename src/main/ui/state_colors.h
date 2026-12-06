#pragma once

#include <types.h>

#include "main/gfx/draw.h"
#include "main/settings.h"

// Single source-of-truth semantic color tables for Project+ Training Mode.
// Strictly separates:
//   - Layer 1 (Timing / Grading feedback): Good / Okay / Bad / Neutral / Muted
//     used by OSDs, Drill Results, Streak Pips, and Frame Advantage readouts.
//   - Layer 2 (Action-State valence palette): coordinated across Frame Meter,
//     Ledgedash HUD, Drill HUD, and Fighter Bars, with Flat Matte Dead Ash-Slate
//     (zero sheen) for unactionable lag/recovery/landing and Hot Amber-Orange
//     for stun.
//   - Layer 3 (World & Overlay semantic visualizers): DI trajectories, always-lit
//     Input Timing Bar terrain, and character Action Overlays.
// Every layer routes cleanly through Display > Theme > Colorblind Mode
// (Off / Deuteran / Protan / Tritan) with zero extra draw calls.
namespace tm {
namespace ui {
    enum GradeKind {
        kGradeGood = 0,
        kGradeOkay = 1,
        kGradeBad = 2,
        kGradeNeutral = 3,
        kGradeMuted = 4,
        kGradeCount
    };

    enum ActionStateColor {
        kStateColorEmpty = 0,      // Idle / empty recessed trough
        kStateColorActionable = 1, // Actionable / Control / Jump / Advantage Gap
        kStateColorGalint = 2,     // Intangible / Invincible / GALINT / XLU cap
        kStateColorStartup = 3,    // Attack/Grab startup, Jumpsquat
        kStateColorStrike = 4,     // Active strike hitbox
        kStateColorGrab = 5,       // Active grabbox / tether
        kStateColorLag = 6,        // Flat Matte Dead Ash-Slate (zero sheen): Recovery / Endlag / Land
        kStateColorStun = 7,       // Hot Amber-Orange: Hitstun / Shieldstun / Grabbed / Hitlag
        kStateColorLedge = 8,      // Ledge Hang
        kStateColorDrop = 9,       // Ledge Drop / Fall off ledge
        kStateColorDodge = 10,     // Airdodge / Evade
        kStateColorCount
    };

    enum DiLineKind {
        kDiLineLive = 0,     // Primary Live DI arc (Electric Sky-Blue -> Crisp White in CB modes)
        kDiLineSurvival = 1, // Whisper-thin Survival DI guide (~47% alpha, routes through kGradeGood)
        kDiLineCombo = 2,    // Whisper-thin Combo DI guide (~47% alpha, routes through kGradeBad)
        kDiLineNoDi = 3,     // Whisper-thin No-DI guide (Neutral Cool Gray ~38% alpha)
        kDiLineBlast = 4,    // Blastzone KO danger tint
        kDiLineSdiA = 5,     // Alternating SDI hitlag shift tick A
        kDiLineSdiB = 6,     // Alternating SDI hitlag shift tick B
        kDiLineCount
    };

    enum TimingTerrainKind {
        kTimingEarlyLate = 0, // Always-lit Early/Late red zone (or CB Bad)
        kTimingWindow = 1,    // Always-lit active success window (Mint-Green or CB Good)
        kTimingMid = 2,       // Warm Gold mid-grade (or CB Okay)
        kTimingHitlag = 3,    // Crisp icy-white hitlag freeze underline
        kTimingTerrainCount
    };

    static inline u8 clampColorblindMode(u8 mode)
    {
        return mode < main::kColorblindCount ? mode : static_cast<u8>(main::kColorblindOff);
    }

#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__) && !defined(TM_DEFINE_STATE_COLORS_EXTRA)
    gfx::Rgba gradeColor(u8 grade, u8 mode);
    gfx::Rgba remapGradeColor(gfx::Rgba c, u8 mode);
    gfx::Rgba stateColor(u8 state, u8 mode);
    gfx::Rgba diLineColor(u8 kind, u8 mode);
    gfx::Rgba timingTerrainColor(u8 kind, u8 mode);
    gfx::Rgba timingWavedashColor(int lateIdx, u8 mode);
    gfx::Rgba overlayTintRgba(u8 choice, u8 mode);
#else
#ifdef TM_DEFINE_STATE_COLORS_EXTRA
#define TM_STATE_COLOR_FN
#else
#define TM_STATE_COLOR_FN static inline
#endif
    TM_STATE_COLOR_FN gfx::Rgba gradeColor(u8 grade, u8 mode)
    {
        static const gfx::Rgba kGrade[main::kColorblindCount][kGradeCount] = {
            // Off (Standard locked palette; exact match to osd::kGreen/kYellow/kRed/kWhite)
            {0x4ADE80FFu, 0xFACC15FFu, 0xFF948AFFu, 0xF1F5F9FFu, 0x8C96A4FFu},
            // Deuteran (M-cone / green-weak)
            {0x33C4FFFFu, 0xFFE044FFu, 0xE82A74FFu, 0xF1F5F9FFu, 0x8C96A4FFu},
            // Protan (L-cone / red-weak)
            {0x38D0FFFFu, 0xFFF05AFFu, 0xE07418FFu, 0xF1F5F9FFu, 0x8C96A4FFu},
            // Tritan (S-cone / blue-yellow weak)
            {0x14E6DCFFu, 0xFF9EC8FFu, 0xF22E3EFFu, 0xF1F5F9FFu, 0x8C96A4FFu}
        };
        u8 m = clampColorblindMode(mode);
        u8 g = grade < kGradeCount ? grade : static_cast<u8>(kGradeNeutral);
        return kGrade[m][g];
    }

    // Remaps standard OSD/HUD grading colors (kGreen/kYellow/kRed/kHudGreen/kHudWarn/kHudRed)
    // to the active Colorblind Mode while passing Off and neutral colors through unchanged.
    TM_STATE_COLOR_FN gfx::Rgba remapGradeColor(gfx::Rgba c, u8 mode)
    {
        u8 m = clampColorblindMode(mode);
        if (m == main::kColorblindOff)
        {
            return c;
        }
        static const u32 kSrc[13] = {
            0x4ADE8000u, 0x4CE68800u, 0x3CE89000u, 0x22C55E00u,
            0xFACC1500u, 0xFFE24A00u, 0xFFD30000u, 0xFFB84800u, 0xF59E0B00u,
            0xFF948A00u, 0xFF665800u, 0xEF444400u, 0xDC444400u
        };
        u32 rgb = c & 0xFFFFFF00u;
        for (int i = 0; i < 13; i++)
        {
            if (rgb == kSrc[i])
            {
                u8 g = static_cast<u8>(i < 4 ? kGradeGood : (i < 9 ? kGradeOkay : kGradeBad));
                return (gradeColor(g, m) & 0xFFFFFF00u) | (c & 0xFFu);
            }
        }
        return c;
    }

    TM_STATE_COLOR_FN gfx::Rgba stateColor(u8 state, u8 mode)
    {
        static const gfx::Rgba kState[main::kColorblindCount][kStateColorCount] = {
            // Off (Standard locked action-state valence palette)
            {
                0x18202ADCu, // Empty / Idle trough
                0x3CE072FFu, // Actionable / Control / Jump (Emerald Green)
                0x6EF8F2FFu, // Intangible / GALINT (Bright Ice-Aqua)
                0x3B8BFFFFu, // Startup (Cobalt Sky-Blue)
                0xF23848FFu, // Active Strike (Vivid Crimson Red)
                0xCC4CF5FFu, // Active Grab / Tether (Vivid Magenta-Purple)
                0x4C505EFFu, // Lag / Recovery / Land (Flat Matte Dead Ash-Slate)
                0xF59824FFu, // Stun / Hitlag (Hot Amber-Orange)
                0x8C96A4FFu, // Ledge Hang (Neutral Stone Gray)
                0xDFC460FFu, // Ledge Drop (Warm Sand)
                0x6E78FFFFu  // Airdodge / Evade (Indigo-Violet)
            },
            // Deuteran (M-cone / green-weak)
            {
                0x18202ADCu, 0x33C4FFFFu, 0xC4FFFFFFu, 0x2563EBFFu, 0xE82A74FFu,
                0xFF99F0FFu, 0x464A56FFu, 0xFFE044FFu, 0x8C96A4FFu, 0xF5E8B0FFu, 0x4F46E5FFu
            },
            // Protan (L-cone / red-weak)
            {
                0x18202ADCu, 0x38D0FFFFu, 0xDCFFFFFFu, 0x245CE6FFu, 0xFF801CFFu,
                0xE8D8FFFFu, 0x424652FFu, 0xFFF05AFFu, 0x8C96A4FFu, 0xE8DC9CFFu, 0x5B82FFFFu
            },
            // Tritan (S-cone / blue-yellow weak)
            {
                0x18202ADCu, 0x14E6DCFFu, 0xF4FAFFFFu, 0x0E8FA8FFu, 0xF22E3EFFu,
                0xFF8CC8FFu, 0x464A56FFu, 0xFF7868FFu, 0x8C96A4FFu, 0xC2DCE0FFu, 0x1A627AFFu
            }
        };
        u8 m = clampColorblindMode(mode);
        u8 s = state < kStateColorCount ? state : static_cast<u8>(kStateColorEmpty);
        return kState[m][s];
    }

    TM_STATE_COLOR_FN gfx::Rgba diLineColor(u8 kind, u8 mode)
    {
        u8 m = clampColorblindMode(mode);
        if (kind == kDiLineLive)
        {
            // Electric Sky-Blue in Standard; Crisp White in all CB modes so it never
            // collides with Sky-Cyan / Teal Survival guides.
            return m == main::kColorblindOff ? 0x1E96FFFFu : 0xF8FAFCFFu;
        }
        if (kind == kDiLineSurvival)
        {
            return (gradeColor(kGradeGood, m) & 0xFFFFFF00u) | 0x94u;
        }
        if (kind == kDiLineCombo)
        {
            // High-luminance translucent guides so Deuteran/Protan/Tritan stay crisp over
            // dark stages (FD) AND 480i CRT without overpowering 100%-opaque Live DI.
            static const gfx::Rgba kCombo[main::kColorblindCount] = {
                0xFF948A9Cu, // Off: bright coral-red (~61% alpha)
                0xFF66B29Cu, // Deuteran: bright vivid rose-magenta (~61% alpha)
                0xFFA0389Cu, // Protan: bright luminous amber-orange (~61% alpha)
                0xFF64709Cu  // Tritan: bright vivid crimson-coral (~61% alpha)
            };
            return kCombo[m];
        }
        if (kind == kDiLineNoDi)
        {
            return 0xC8D2DC78u;
        }
        if (kind == kDiLineBlast)
        {
            static const gfx::Rgba kBlast[main::kColorblindCount] = {
                0xFF2020FFu, 0xE82A74FFu, 0xFF801CFFu, 0xF22E3EFFu
            };
            return kBlast[m];
        }
        if (kind == kDiLineSdiA)
        {
            return m == main::kColorblindTritan ? 0x14E6DCFFu : 0x38E8FFFFu;
        }
        if (kind == kDiLineSdiB)
        {
            return m == main::kColorblindProtan ? 0xFFF05AFFu : 0xB878FFFFu;
        }
        return 0xF8FAFCFFu;
    }

    TM_STATE_COLOR_FN gfx::Rgba timingTerrainColor(u8 kind, u8 mode)
    {
        u8 m = clampColorblindMode(mode);
        if (kind == kTimingHitlag)
        {
            return 0xF4FAFFFFu;
        }
        if (m != main::kColorblindOff)
        {
            if (kind == kTimingWindow) return gradeColor(kGradeGood, m);
            if (kind == kTimingMid) return gradeColor(kGradeOkay, m);
            return gradeColor(kGradeBad, m);
        }
        if (kind == kTimingWindow) return 0x8AF09AFFu;
        if (kind == kTimingMid) return 0xD8BC4CFFu;
        return 0xF05E64FFu;
    }

    TM_STATE_COLOR_FN gfx::Rgba timingWavedashColor(int lateIdx, u8 mode)
    {
        int idx = lateIdx < 0 ? 0 : (lateIdx > 7 ? 7 : lateIdx);
        u8 m = clampColorblindMode(mode);
        if (m != main::kColorblindOff)
        {
            u8 g = static_cast<u8>(idx == 0 ? kGradeGood : (idx <= 2 ? kGradeOkay : kGradeBad));
            return gradeColor(g, m);
        }
        static const gfx::Rgba kWdGrad[8] = {
            0x8AF09AFFu, 0xA8EA7EFFu, 0xC8E064FFu, 0xE2D052FFu,
            0xF0BC46FFu, 0xF6A442FFu, 0xF48A48FFu, 0xF06E54FFu
        };
        return kWdGrad[idx];
    }

    // Character Action Overlay sub-color tint (choice = game::OverlayChoice 1..8 = Red..Orange).
    // Standard mode preserves the exact locked Brawl/P+ tint table; Colorblind modes remap
    // Red/Green/Yellow/Cyan/Orange cleanly for accessible fighter-state flashes.
    TM_STATE_COLOR_FN gfx::Rgba overlayTintRgba(u8 choice, u8 mode)
    {
        if (choice < 1u || choice > 8u)
        {
            return 0u;
        }
        static const gfx::Rgba kTint[main::kColorblindCount][8] = {
            // Off: Red, Green, Blue, Yellow, White, Black, Cyan, Orange
            {0xE63746AFu, 0x2DD273AFu, 0x4182F5AFu, 0xF5CD32AFu, 0xEBF0F8AFu, 0x20242CB9u, 0x2DD7E1AFu, 0xF5822DAFu},
            // Deuteran (M-cone): Red->Magenta, Green->Sky-Cyan, Yellow->Bright Gold, Orange->Deep Amber
            {0xE82A74AFu, 0x33C4FFAFu, 0x2563EBAFu, 0xFFE044AFu, 0xEBF0F8AFu, 0x20242CB9u, 0xC4FFFFAFu, 0xF59E0BAFu},
            // Protan (L-cone): Red->Vivid Orange, Green->Sky-Cyan, Yellow->Lemon Gold, Orange->Magenta
            {0xFF801CAFu, 0x38D0FFAFu, 0x245CE6AFu, 0xFFF05AAFu, 0xEBF0F8AFu, 0x20242CB9u, 0xDCFFFFAFu, 0xE860C8AFu},
            // Tritan (S-cone): Red->Crimson, Green->Teal, Blue->Deep Ocean, Yellow->Pink, Orange->Coral
            {0xF22E3EAFu, 0x14E6DCAFu, 0x0E8FA8AFu, 0xFF9EC8AFu, 0xEBF0F8AFu, 0x20242CB9u, 0x8EF8F0AFu, 0xFF7868AFu}
        };
        return kTint[clampColorblindMode(mode)][choice - 1u];
    }
#undef TM_STATE_COLOR_FN
#endif

    // Active Colorblind Mode from live settings (0 when uninitialized).
    static inline u8 activeColorblindMode()
    {
        const main::Settings& s = main::settings();
        return s.size ? clampColorblindMode(s.osd.colorblindMode) : static_cast<u8>(main::kColorblindOff);
    }
}
}
