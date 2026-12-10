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
        kDiLineLive = 0,     // Primary Live DI arc (Solar Gold #FFD400 -> Crisp White in CB modes)
        kDiLineSurvival = 1, // Bold single-pass Survival DI guide (~80% alpha, routes through kGradeGood in CB)
        kDiLineCombo = 2,    // Bold single-pass Combo DI guide (~82% alpha)
        kDiLineNoDi = 3,     // Whisper-thin No-DI guide (Neutral Cool Gray ~47% alpha)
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
            // Off (Bold arcade palette; exact match to osd::kGreen/kYellow/kRed/kWhite)
            {0x2CE872FFu, 0xFFD426FFu, 0xFF4250FFu, 0xF1F5F9FFu, 0x8C96A4FFu},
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
        static const u32 kSrc[17] = {
            0x2CE87200u, 0x4ADE8000u, 0x4CE68800u, 0x3CE89000u, 0x22C55E00u,
            0xFFD42600u, 0xFACC1500u, 0xFFE24A00u, 0xFFD30000u, 0xFFB84800u, 0xF59E0B00u, 0xFA961C00u,
            0xFF425000u, 0xFF948A00u, 0xFF665800u, 0xEF444400u, 0xDC444400u
        };
        u32 rgb = c & 0xFFFFFF00u;
        for (int i = 0; i < 17; i++)
        {
            if (rgb == kSrc[i])
            {
                u8 g = static_cast<u8>(i < 5 ? kGradeGood : (i < 12 ? kGradeOkay : kGradeBad));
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
                0x181818DCu, // Empty / Idle trough (neutral charcoal)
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
                0x181818DCu, 0x33C4FFFFu, 0xC4FFFFFFu, 0x1D64F0FFu, 0xE82A74FFu,
                0xFF99F0FFu, 0x464A56FFu, 0xFFE044FFu, 0x8C96A4FFu, 0xF5E8B0FFu, 0xB06CFFFFu
            },
            // Protan (L-cone / red-weak)
            {
                0x181818DCu, 0x20C4FFFFu, 0xDCFFFFFFu, 0x245CE6FFu, 0xFF801CFFu,
                0xE85CE0FFu, 0x424652FFu, 0xFFF05AFFu, 0x8C96A4FFu, 0xE8DC9CFFu, 0x5B82FFFFu
            },
            // Tritan (S-cone / blue-yellow weak)
            {
                0x181818DCu, 0x14E6DCFFu, 0xF4FAFFFFu, 0x0E8FA8FFu, 0xF22E3EFFu,
                0xFF8CC8FFu, 0x464A56FFu, 0xFF7868FFu, 0x8C96A4FFu, 0xFF96A8FFu, 0x1A627AFFu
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
            // Solar Gold (#FFD400) in Standard: zero clash with blue skies, green grass,
            // red hitboxes, or Survival/Combo guides. Crisp White in all CB modes.
            return m == main::kColorblindOff ? 0xFFD400FFu : 0xF8FAFCFFu;
        }
        if (kind == kDiLineSurvival)
        {
            if (m == main::kColorblindOff)
            {
                return 0x00E858CCu; // Bold emerald (~80% alpha, single-pass zero casing)
            }
            return (gradeColor(kGradeGood, m) & 0xFFFFFF00u) | 0xCCu;
        }
        if (kind == kDiLineCombo)
        {
            // Bold single-pass guides (~82% alpha) so bright stages and 480i CRT stay crisp
            // without adding dark ink-casing bloat over active hurtboxes.
            static const gfx::Rgba kCombo[main::kColorblindCount] = {
                0xFF1E32D2u, // Off: bold crimson (~82% alpha)
                0xFF66B2D2u, // Deuteran: vivid rose-magenta (~82% alpha)
                0xFFA038D2u, // Protan: luminous amber-orange (~82% alpha)
                0xFF6470D2u  // Tritan: vivid crimson-coral (~82% alpha)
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
        if (kind == kTimingWindow) return 0x24E46CFFu;
        if (kind == kTimingMid) return 0xF7C828FFu;
        return 0xE82C3CFFu;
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
            0x24E46CFFu, 0x5EE854FFu, 0xA4E832FFu, 0xE8DC24FFu,
            0xF7C01CFFu, 0xFA961CFFu, 0xF66428FFu, 0xE82C3CFFu
        };
        return kWdGrad[idx];
    }

    // Character Action Overlay sub-color tint (choice = game::OverlayChoice 2..9 = Red..Orange).
    // Standard mode preserves the exact locked Brawl/P+ tint table; Colorblind modes remap
    // Red/Green/Yellow/Cyan/Orange cleanly for accessible fighter-state flashes.
    TM_STATE_COLOR_FN gfx::Rgba overlayTintRgba(u8 choice, u8 mode)
    {
        if (choice < 2u || choice > 9u)
        {
            return 0u;
        }
        static const gfx::Rgba kTint[main::kColorblindCount][8] = {
            // Off: Red, Green, Blue, Yellow, White, Black, Cyan, Orange
            {0xE63746AFu, 0x2DD273AFu, 0x4182F5AFu, 0xF5CD32AFu, 0xEBF0F8AFu, 0x20242CB9u, 0x2DD7E1AFu, 0xF5822DAFu},
            // Deuteran (M-cone): Red->Magenta, Green->Deep Sky, Yellow->Gold, Cyan->Ice Aqua, Orange->Amber
            {0xE82A74AFu, 0x2090FFAFu, 0x2563EBAFu, 0xFFE044AFu, 0xF4F7FCAFu, 0x20242CB9u, 0xDCF8FFAFu, 0xF59E0BAFu},
            // Protan (L-cone): Red->Deep Burnt Amber, Green->Deep Sky, Yellow->Lemon, Cyan->Ice Aqua, Orange->Bright Gold
            {0xC84A00AFu, 0x1888FFAFu, 0x245CE6AFu, 0xFFF05AAFu, 0xF4F7FCAFu, 0x20242CB9u, 0xDCFAFFAFu, 0xFFE848AFu},
            // Tritan (S-cone): Red->Deep Crimson, Green->Teal, Blue->Deep Ocean, Yellow->Pink, Cyan->Ice Mist, Orange->Warm Coral
            {0xD81828AFu, 0x10B8B0AFu, 0x0E8FA8AFu, 0xFF9EC8AFu, 0xF4F7FCAFu, 0x20242CB9u, 0xE8FAFFAFu, 0xFFA290AFu}
        };
        return kTint[clampColorblindMode(mode)][choice - 2u];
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
