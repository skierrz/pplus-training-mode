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

    enum LedgedashCellToken {
        kLedgeTokEmpty = 0,
        kLedgeTokLedge = 1,
        kLedgeTokFall = 2,
        kLedgeTokFastfall = 3,
        kLedgeTokJump = 4,
        kLedgeTokDodge = 5,
        kLedgeTokLand = 6,
        kLedgeTokAttack = 7,
        kLedgeTokGalint = 8,
        kLedgeTokVuln = 9,
        kLedgeTokCount
    };

    static inline u8 clampColorblindMode(u8 mode)
    {
        return mode < main::kColorblindCount ? mode : static_cast<u8>(main::kColorblindOff);
    }

#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__) && !defined(TM_DEFINE_STATE_COLORS_EXTRA)
    gfx::Rgba gradeColor(u8 grade, u8 mode);
    gfx::Rgba remapGradeColor(gfx::Rgba c, u8 mode);
    gfx::Rgba stateColor(u8 state, u8 mode);
    gfx::Rgba ledgedashCellColor(u8 token, u8 mode);
    gfx::Rgba diLineColor(u8 kind, u8 mode);
    gfx::Rgba timingTerrainColor(u8 kind, u8 mode);
    gfx::Rgba timingWavedashColor(int lateIdx, u8 mode);
    gfx::Rgba overlayTintRgba(u8 choice, u8 mode);
    u8 activeColorblindMode();
#elif defined(TM_MODULE_MAIN) && defined(__MWERKS__) && !defined(TM_DEFINE_STATE_COLORS_MAIN)
    gfx::Rgba gradeColor(u8 grade, u8 mode);
    gfx::Rgba remapGradeColor(gfx::Rgba c, u8 mode);
    u8 activeColorblindMode();
#else
#if defined(TM_DEFINE_STATE_COLORS_EXTRA) || defined(TM_DEFINE_STATE_COLORS_MAIN)
#define TM_STATE_COLOR_FN
#else
#define TM_STATE_COLOR_FN static inline
#endif
    TM_STATE_COLOR_FN gfx::Rgba gradeColor(u8 grade, u8 mode)
    {
        static const gfx::Rgba kGrade[main::kColorblindCount][kGradeCount] = {
            // Off (Bold arcade palette; exact match to osd::kGreen/kYellow/kRed/kWhite)
            {0x2CE872FFu, 0xFFD426FFu, 0xFF4250FFu, 0xF1F5F9FFu, 0x8C96A4FFu},
            // Deuteran (M-cone / green-weak; deep burnt vermilion avoids neutral olive-gray collapse)
            {0x33C4FFFFu, 0xFFF048FFu, 0xA82C00FFu, 0xF1F5F9FFu, 0x8C96A4FFu},
            // Protan (L-cone / red-weak)
            {0x38D0FFFFu, 0xFFF458FFu, 0x9C3400FFu, 0xF1F5F9FFu, 0x8C96A4FFu},
            // Tritan (S-cone / blue-yellow weak; bold vivid coral-orange avoids pastel sky washout)
            {0x14E6DCFFu, 0xFF8C3CFFu, 0xA80C1CFFu, 0xF1F5F9FFu, 0x8C96A4FFu}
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
        static const u32 kSrc[18] = {
            0x2CE87200u, 0x4ADE8000u, 0x4CE68800u, 0x3CE89000u, 0x22C55E00u,
            0xFFD42600u, 0xFACC1500u, 0xFFE24A00u, 0xFFD30000u, 0xFFB84800u, 0xF59E0B00u, 0xFA961C00u,
            0xFF425000u, 0xFF948A00u, 0xFF665800u, 0xEF444400u, 0xDC444400u, 0xFF5A5E00u
        };
        u32 rgb = c & 0xFFFFFF00u;
        for (int i = 0; i < 18; i++)
        {
            if (rgb == kSrc[i])
            {
                u8 g = static_cast<u8>(i < 5 ? kGradeGood : (i < 12 ? kGradeOkay : kGradeBad));
                return (gradeColor(g, m) & 0xFFFFFF00u) | (c & 0xFFu);
            }
        }
        return c;
    }

#ifndef TM_DEFINE_STATE_COLORS_MAIN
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
                0x5B5F68FFu, // Lag / Recovery / Land (Flat Matte Dead Ash-Slate)
                0xF59824FFu, // Stun / Hitlag (Hot Amber-Orange)
                0xC6CBD2FFu, // Ledge Hang (Neutral Silver)
                0xDFC460FFu, // Ledge Drop (Warm Sand)
                0x7A62FFFFu  // Airdodge / Evade (Indigo-Violet)
            },
            // Deuteran (M-cone / green-weak)
            {
                0x181818DCu, 0x33C4FFFFu, 0xC4FFFFFFu, 0x0C38A8FFu, 0xE82A74FFu,
                0xFF88D0FFu, 0x5B5F68FFu, 0xFFE044FFu, 0xC6CBD2FFu, 0xF5E8B0FFu, 0x7858F0FFu
            },
            // Protan (L-cone / red-weak)
            {
                0x181818DCu, 0x20C4FFFFu, 0xDCFFFFFFu, 0x0C34A0FFu, 0xFF801CFFu,
                0xD848B8FFu, 0x5B5F68FFu, 0xFFF05AFFu, 0xC6CBD2FFu, 0xE8DC9CFFu, 0x5B82FFFFu
            },
            // Tritan (S-cone / blue-yellow weak)
            {
                0x181818DCu, 0x14E6DCFFu, 0xF4FAFFFFu, 0x0C8CA6FFu, 0xF22E3EFFu,
                0x9C1C54FFu, 0x5B5F68FFu, 0xFFA4A8FFu, 0xC6CBD2FFu, 0xFF96A8FFu, 0x1C4E66FFu
            }
        };
        u8 m = clampColorblindMode(mode);
        u8 s = state < kStateColorCount ? state : static_cast<u8>(kStateColorEmpty);
        return kState[m][s];
    }

    // 31-frame P+ Ledgedash HUD cell palette (neutral silver Ledge #C6CBD2 vs deep dead-ash
    // Land #5B5F68, distinct darker Fastfall shade, Ice-Aqua GALINT, and magenta Attack
    // distinct from crimson Vuln across all 4 color vision modes).
    TM_STATE_COLOR_FN gfx::Rgba ledgedashCellColor(u8 token, u8 mode)
    {
        static const gfx::Rgba kLedge[main::kColorblindCount][kLedgeTokCount] = {
            // Off: Empty, Ledge, Fall, Fastfall, Jump, Dodge, Land, Attack, GALINT, Vuln
            {
                0x1C1C1CB8u, 0xC6CBD2FFu, 0xDFC460FFu, 0xB08822FFu, 0x3CE072FFu,
                0x5874FFFFu, 0x5B5F68FFu, 0xE64CF5FFu, 0x6EF8F2FFu, 0xFF3242FFu
            },
            // Deuteran
            {
                0x1C1C1CB8u, 0xC6CBD2FFu, 0xFFF444FFu, 0xC89400FFu, 0x1E54FFFFu,
                0x0A1488FFu, 0x5B5F68FFu, 0xDD4477FFu, 0x00B8FFFFu, 0xA82C00FFu
            },
            // Protan
            {
                0x1C1C1CB8u, 0xC6CBD2FFu, 0xFFF64CFFu, 0xC89C00FFu, 0x1E50FFFFu,
                0x0A1488FFu, 0x5B5F68FFu, 0x228866FFu, 0x00ACFFFFu, 0x9C3400FFu
            },
            // Tritan
            {
                0x1C1C1CB8u, 0xC6CBD2FFu, 0xFFC264FFu, 0xFF7230FFu, 0x009EA8FFu,
                0x04384EFFu, 0x5B5F68FFu, 0x552255FFu, 0x00FFF0FFu, 0xA80C1CFFu
            }
        };
        u8 m = clampColorblindMode(mode);
        u8 t = token < kLedgeTokCount ? token : static_cast<u8>(kLedgeTokEmpty);
        return kLedge[m][t];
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
                0xFF4252D2u  // Tritan: vivid crimson-coral (~82% alpha)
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
                0xFF2020FFu, 0xD81B60FFu, 0xA84200FFu, 0xB81020FFu
            };
            return kBlast[m];
        }
        if (kind == kDiLineSdiA)
        {
            static const gfx::Rgba kSdiA[main::kColorblindCount] = {
                0x38E8FFFFu, 0xFFF048FFu, 0xFFF458FFu, 0xFF8C3CFFu
            };
            return kSdiA[m];
        }
        if (kind == kDiLineSdiB)
        {
            static const gfx::Rgba kSdiB[main::kColorblindCount] = {
                0xB878FFFFu, 0x1E50F0FFu, 0x2654F0FFu, 0x126688FFu
            };
            return kSdiB[m];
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
        return 0xCC1424FFu;
    }

    TM_STATE_COLOR_FN gfx::Rgba timingWavedashColor(int lateIdx, u8 mode)
    {
        int idx = lateIdx < 0 ? 0 : (lateIdx > 7 ? 7 : lateIdx);
        u8 m = clampColorblindMode(mode);
        static const gfx::Rgba kWdGrad[main::kColorblindCount][8] = {
            // Off: Emerald-Mint -> Spring Lime -> Chartreuse -> Gold -> Amber -> Orange -> Vermilion -> Crimson
            {
                0x00E884FFu, 0x72F038FFu, 0xC6EC18FFu, 0xFFE41CFFu,
                0xFFAE14FFu, 0xFA7414FFu, 0xF04424FFu, 0xCC1424FFu
            },
            // Deuteran: Electric Aqua -> Sky -> Royal Blue -> Deep Navy -> Lemon -> Gold -> Burnt Orange -> Vermilion
            {
                0x38E4FFFFu, 0x18A2FFFFu, 0x1E5CF8FFu, 0x1022A8FFu,
                0xFFF444FFu, 0xE89C00FFu, 0xD45800FFu, 0xA82C00FFu
            },
            // Protan: Electric Aqua -> Sky -> Royal Blue -> Deep Indigo -> Bright Lemon -> Gold -> Burnt Orange -> Rust
            {
                0x2CE8FFFFu, 0x189EFFFFu, 0x1E58F8FFu, 0x1222A4FFu,
                0xFFF64CFFu, 0xF2B000FFu, 0xD46800FFu, 0x9C3400FFu
            },
            // Tritan: Bright Aqua -> Vivid Teal -> Ocean -> Deep Ocean -> Warm Amber -> Bold Coral -> Crimson -> Deep Red
            {
                0x0AF6EEFFu, 0x06C0C6FFu, 0x088A9EFFu, 0x08506AFFu,
                0xFFC062FFu, 0xFF7C38FFu, 0xE2242EFFu, 0xA80C1CFFu
            }
        };
        return kWdGrad[m][idx];
    }

    // Character Action Overlay sub-color tint (choice = game::OverlayChoice 2..9 = Red..Orange).
    // Standard mode preserves the exact locked Brawl/P+ tint table; Colorblind modes remap
    // every pair cleanly (including Movement Green/Blue, White/Cyan, Yellow/Orange).
    TM_STATE_COLOR_FN gfx::Rgba overlayTintRgba(u8 choice, u8 mode)
    {
        if (choice < 2u || choice > 9u)
        {
            return 0u;
        }
        static const gfx::Rgba kTint[main::kColorblindCount][8] = {
            // Off: Red, Green, Blue, Yellow, White, Black, Cyan, Orange
            {0xE63746AFu, 0x2DD273AFu, 0x4182F5AFu, 0xF5CD32AFu, 0xEBF0F8AFu, 0x20242CB9u, 0x2DD7E1AFu, 0xF5822DAFu},
            // Deuteran: Red->Magenta, Green->Sky, Blue->Deep Cobalt, Yellow->Gold, Cyan->Ice Sky, Orange->Deep Amber
            {0xE82A74AFu, 0x24A8FFAFu, 0x0E3CC0AFu, 0xFFE848AFu, 0xF4F7FCAFu, 0x20242CB9u, 0x8CE8FFAFu, 0xC87A08AFu},
            // Protan: Red->Burnt Amber, Green->Sky, Blue->Deep Navy, Yellow->Lemon, Cyan->Ice Sky, Orange->Warm Gold
            {0xC84A00AFu, 0x20A6FFAFu, 0x0E38B8AFu, 0xFFF460AFu, 0xF4F7FCAFu, 0x20242CB9u, 0x72DCFFAFu, 0xE08A18AFu},
            // Tritan: Red->Deep Crimson, Green->Teal, Blue->Deep Ocean, Yellow->Amber, Cyan->Ice Mist, Orange->Coral
            {0xA80C1CAFu, 0x10CCC2AFu, 0x0C5A74AFu, 0xFFAE52AFu, 0xF4F7FCAFu, 0x20242CB9u, 0x9CF6FAAFu, 0xF05830AFu}
        };
        return kTint[clampColorblindMode(mode)][choice - 2u];
    }
#endif
    // Active Colorblind Mode from live settings (0 when uninitialized).
    TM_STATE_COLOR_FN u8 activeColorblindMode()
    {
        const main::Settings& s = main::settings();
        return s.size ? clampColorblindMode(s.osd.colorblindMode) : static_cast<u8>(main::kColorblindOff);
    }
#undef TM_STATE_COLOR_FN
#endif
}
}
