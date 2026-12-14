#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/attack_editor_core.h"
#include "extra/kb_solver_core.h"
#include "extra/move_framedata_core.h"
#include "main/storage/share_code.h"

// Pure C++03 core logic for Study Tools (Move & Kill-% Lab,
// Ripple's In-Game Attack Stat Editor, and Base32 Lab Share Codes).
// Zero Brawl headers, zero GX, zero heap allocation; 100% host-testable.
namespace tm {
namespace extra {
    enum StudyModalKind {
        kStudyModalNone = 0u,
        kStudyModalMoveKb = 1u,
        kStudyModalAttackEdit = 2u,
        kStudyModalShareCode = 3u,
        kStudyModalTechGuide = 4u,
        kStudyModalWarmup = 5u
    };

    enum StudyPosPreset {
        kStudyPosCurrent = 0u,
        kStudyPosCenter = 1u,
        kStudyPosEdge = 2u,
        kStudyPosCount = 3u
    };

    enum StudyShareScope {
        kStudyShareLab = 0u,     // Lab, CPU, Combo, Stage, RNG, Mechanics
        kStudyShareVisuals = 1u, // Display, Info, OSDs, Overlays, Input Viewer
        kStudyShareAll = 2u,     // Full Lab Setup
        kStudyShareScopeCount = 3u
    };

    // Fallback reference victims when training solo without an active CPU fighter
    // (exact P+ 3.2.1b Weight / Air_Accel_Y / Air_Speed_Y_Stable / Air_Brake_X).
    struct StudyRefVictim {
        const char* name;
        float weight;
        float gravity;
        float maxFall;
        float airFriction;
    };

    enum { kStudyRefVictimCount = 5 };

    static inline const StudyRefVictim& studyRefVictim(int idx)
    {
        static const StudyRefVictim kRefs[kStudyRefVictimCount] = {
            {"Fox",        75.0f, 0.230f, 2.80f, 0.020f},
            {"Marth",      87.0f, 0.085f, 2.20f, 0.005f},
            {"Falcon",    104.0f, 0.130f, 2.90f, 0.010f},
            {"Donkey Kong",114.0f, 0.100f, 2.40f, 0.020f},
            {"Jigglypuff", 60.0f, 0.064f, 1.30f, 0.050f}
        };
        if (idx < 0 || idx >= kStudyRefVictimCount)
        {
            idx = 0;
        }
        return kRefs[idx];
    }

    // Controls (bindings/Code Menu/menu style) and Recording slots stay strictly user-local.
    static const u32 kStudyShareForbiddenMask = (1u << storage::kAreaControls) | (1u << storage::kAreaRecording);
    static const u32 kStudyShareAllowedMask = storage::kAllAreas & ~kStudyShareForbiddenMask;

    inline u32 studyShareScopeMask(u8 scope)
    {
        if (scope == kStudyShareVisuals)
        {
            return storage::kShareMaskVisuals;
        }
        if (scope == kStudyShareAll)
        {
            return kStudyShareAllowedMask;
        }
        return storage::kShareMaskLab | (1u << storage::kAreaGeneral);
    }

    // Maps standard Brawl/P+ PSA subaction names to plain Smash English labels;
    // falls back verbatim for fighter-specific special variants.
    static inline const char* studyFriendlyMoveName(const char* psaName)
    {
        if (psaName == NULL || psaName[0] == '\0')
        {
            return "Move";
        }
        static const struct { const char* psa; const char* plain; } kNames[] = {
            {"Attack11",         "Jab 1"},
            {"Attack12",         "Jab 2"},
            {"Attack13",         "Jab 3"},
            {"Attack100Start",   "Rapid Jab Start"},
            {"Attack100",        "Rapid Jab"},
            {"Attack100End",     "Rapid Jab End"},
            {"AttackDash",       "Dash Attack"},
            {"AttackS3Hi",       "F-Tilt (Up)"},
            {"AttackS3S",        "F-Tilt"},
            {"AttackS3",         "F-Tilt"},
            {"AttackS3Lw",       "F-Tilt (Down)"},
            {"AttackHi3",        "U-Tilt"},
            {"AttackLw3",        "D-Tilt"},
            {"AttackS4Hi",       "F-Smash (Up)"},
            {"AttackS4S",        "F-Smash"},
            {"AttackS4",         "F-Smash"},
            {"AttackS4Lw",       "F-Smash (Down)"},
            {"AttackHi4",        "U-Smash"},
            {"AttackLw4",        "D-Smash"},
            {"AttackAirN",       "N-Air"},
            {"AttackAirF",       "F-Air"},
            {"AttackAirB",       "B-Air"},
            {"AttackAirHi",      "U-Air"},
            {"AttackAirLw",      "D-Air"},
            {"Catch",            "Grab"},
            {"CatchDash",        "Dash Grab"},
            {"CatchTurn",        "Pivot Grab"},
            {"CatchAttack",      "Pummel"},
            {"ThrowF",           "F-Throw"},
            {"ThrowB",           "B-Throw"},
            {"ThrowHi",          "U-Throw"},
            {"ThrowLw",          "D-Throw"},
            {"CliffAttackQuick", "Ledge Atk (<100%)"},
            {"CliffAttackSlow",  "Ledge Atk (100%+)"},
            {"DownAttackU",      "Getup Atk (Up)"},
            {"DownAttackD",      "Getup Atk (Down)"},
            {"GlideAttack",      "Glide Attack"},
            {"SpecialN",         "Neutral B"},
            {"SpecialAirN",      "Air Neutral B"},
            {"SpecialS",         "Side B"},
            {"SpecialAirS",      "Air Side B"},
            {"SpecialHi",        "Up B"},
            {"SpecialAirHi",     "Air Up B"},
            {"SpecialLw",        "Down B"},
            {"SpecialAirLw",     "Air Down B"}
        };
        for (u32 i = 0u; i < sizeof(kNames) / sizeof(kNames[0]); i++)
        {
            if (strcmp(psaName, kNames[i].psa) == 0)
            {
                return kNames[i].plain;
            }
        }
        return psaName;
    }

    inline const char* studyShareScopeName(u8 scope)
    {
        if (scope == kStudyShareVisuals) return "Visuals & OSDs";
        if (scope == kStudyShareAll) return "Full Setup";
        return "Lab & CPU";
    }

    inline const char* studyBlastZoneShort(int zone)
    {
        if (zone == kKbZoneLeft || zone == kKbZoneRight) return "Side";
        if (zone == kKbZoneTop) return "Top";
        if (zone == kKbZoneBottom) return "Bot";
        return "";
    }

    inline KbHitboxParams studyHitboxFromMoveInfo(const MoveHitboxInfo& hb, float staleMult, bool groundedDef)
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = static_cast<float>(hb.damage);
        h.angleDeg = static_cast<float>(hb.angle);
        h.kbg = static_cast<float>(hb.kbg);
        h.bkb = static_cast<float>(hb.bkb);
        h.wbkb = static_cast<float>(hb.wbkb);
        h.hitlagMult = hb.hitlagMult;
        h.sdiMult = hb.sdiMult;
        h.staleMult = staleMult;
        h.shieldDmg = static_cast<float>(hb.shieldDmg);
        h.groundedDefender = groundedDef;
        h.crouching = false;
        return h;
    }

    inline KbHitboxParams studyHitboxFromEditorStats(const HitboxStats& hb, float staleMult, bool groundedDef)
    {
        KbHitboxParams h = kbDefaultHitbox();
        h.damage = static_cast<float>(hb.damage);
        h.angleDeg = static_cast<float>(hb.angle);
        h.kbg = static_cast<float>(hb.kbg);
        h.bkb = static_cast<float>(hb.bkb);
        h.wbkb = static_cast<float>(hb.wbkb);
        h.hitlagMult = hb.hitlagMult;
        h.sdiMult = hb.sdiMult;
        h.staleMult = staleMult;
        h.shieldDmg = static_cast<float>(hb.shieldDmg);
        h.groundedDefender = groundedDef;
        h.crouching = false;
        return h;
    }

    inline void studySolveMoveKillAndCutoff(const KbHitboxParams& hit, const KbDefenderParams& def,
                                            const KbBlastZones& bz, KbKillPercentResult& outKill,
                                            KbCutoffResult& outCutoff)
    {
        // 1.0% resolution keeps worst-case binary search at <= 10 steps (< 2ms on Wii).
        outKill = kbSolveKillPercent(hit, def, bz, 0, 1.0f);
        outCutoff = kbSolveCutoffPercents(hit, def, 1.0f);
    }

    inline void studyFormatPct(float pct, bool valid, int zone, char* out, int cap)
    {
        if (out == NULL || cap <= 0) return;
        if (!valid || pct < 0.0f)
        {
            snprintf(out, cap, "Never");
            return;
        }
        int p = static_cast<int>(pct + 0.5f);
        const char* z = studyBlastZoneShort(zone);
        if (z[0] != '\0')
        {
            snprintf(out, cap, "%d%% (%s)", p, z);
        }
        else
        {
            snprintf(out, cap, "%d%%", p);
        }
    }

    inline void studyFormatCutoff(float pct, bool valid, char* out, int cap)
    {
        if (out == NULL || cap <= 0) return;
        if (!valid || pct < 0.0f)
        {
            snprintf(out, cap, "Never");
            return;
        }
        int p = static_cast<int>(pct + 0.5f);
        if (p <= 0)
        {
            snprintf(out, cap, "0%% (Always)");
            return;
        }
        snprintf(out, cap, "%d%%", p);
    }

    inline void studyFormatActiveSpans(const MoveProfile& p, char* out, int cap)
    {
        if (out == NULL || cap <= 0) return;
        if (p.activeSpanCount == 0u)
        {
            snprintf(out, cap, "None");
            return;
        }
        int pos = 0;
        out[0] = '\0';
        int shown = p.activeSpanCount > 3u ? 3 : static_cast<int>(p.activeSpanCount);
        for (int i = 0; i < shown; i++)
        {
            const MoveWindow& w = p.activeSpans[i];
            int n = 0;
            if (w.startFrame == w.endFrame)
            {
                n = snprintf(out + pos, cap - pos, "%s%u", i > 0 ? ", " : "", static_cast<unsigned>(w.startFrame));
            }
            else
            {
                n = snprintf(out + pos, cap - pos, "%s%u-%u", i > 0 ? ", " : "",
                             static_cast<unsigned>(w.startFrame), static_cast<unsigned>(w.endFrame));
            }
            if (n <= 0 || pos + n >= cap) break;
            pos += n;
        }
        if (p.activeSpanCount > 3u && pos + 4 < cap)
        {
            snprintf(out + pos, cap - pos, "...");
        }
    }

    inline void studyFormatAutoCancel(const MoveProfile& p, char* out, int cap)
    {
        if (out == NULL || cap <= 0) return;
        if (p.earlyAutoCancelEnd > 0u && p.lateAutoCancelStart > 0u)
        {
            snprintf(out, cap, "1-%u, %u+", static_cast<unsigned>(p.earlyAutoCancelEnd),
                     static_cast<unsigned>(p.lateAutoCancelStart));
        }
        else if (p.earlyAutoCancelEnd > 0u)
        {
            snprintf(out, cap, "1-%u", static_cast<unsigned>(p.earlyAutoCancelEnd));
        }
        else if (p.lateAutoCancelStart > 0u)
        {
            snprintf(out, cap, "%u+", static_cast<unsigned>(p.lateAutoCancelStart));
        }
        else
        {
            snprintf(out, cap, "None");
        }
    }

    inline void studyFormatBodyArmor(const MoveProfile& p, char* out, int cap)
    {
        if (out == NULL || cap <= 0) return;
        if (p.intangibleCount > 0u)
        {
            const MoveWindow& w = p.intangibleWindows[0];
            const char* kind = (p.intangibleKind[0] == kMoveBodyInvincible) ? "Invuln" : "Intang";
            snprintf(out, cap, "%s %u-%u", kind, static_cast<unsigned>(w.startFrame),
                     static_cast<unsigned>(w.endFrame));
            return;
        }
        if (p.armorType != kMoveArmorNone && p.armorStart > 0u)
        {
            const char* ak = (p.armorType == kMoveArmorSuper) ? "Super" : "Armor";
            if (p.armorType == kMoveArmorSuper)
            {
                snprintf(out, cap, "%s %u-%u", ak, static_cast<unsigned>(p.armorStart),
                         static_cast<unsigned>(p.armorEnd));
            }
            else
            {
                snprintf(out, cap, "%s %.0f (%u-%u)", ak, static_cast<double>(p.armorThreshold),
                         static_cast<unsigned>(p.armorStart), static_cast<unsigned>(p.armorEnd));
            }
            return;
        }
        snprintf(out, cap, "None");
    }

    // ---- Attack Stat Editor row descriptors & deterministic steppers --------

    enum StudyAtkRow {
        kAtkRowMove = 0,
        kAtkRowHitbox,
        kAtkRowDamage,
        kAtkRowAngle,
        kAtkRowKbg,
        kAtkRowBkb,
        kAtkRowWbkb,
        kAtkRowSize,
        kAtkRowBone,
        kAtkRowOffX,
        kAtkRowOffY,
        kAtkRowOffZ,
        kAtkRowHitlag,
        kAtkRowSdi,
        kAtkRowShieldDmg,
        kAtkRowRebound,
        kAtkRowFrontOnly,
        kAtkRowUndo,
        kAtkRowRedo,
        kAtkRowResetMove,
        kAtkRowResetAll,
        kAtkRowExportDiff,
        kAtkRowCount
    };

    static inline const char* studyAtkRowLabel(int row)
    {
        static const char* const kLabels[kAtkRowCount] = {
            "Move", "Hitbox", "Damage", "Angle", "KBG", "BKB", "Set KB",
            "Size", "Bone", "X Offset", "Y Offset", "Z Offset",
            "Hitlag x", "SDI x", "Shield Dmg", "Rebound", "Front-Only",
            "Undo", "Redo", "Reset Move", "Reset All", "Export Diff Log"
        };
        return (row >= 0 && row < kAtkRowCount) ? kLabels[row] : "";
    }

    inline AtkField studyAtkRowToField(int row)
    {
        switch (row)
        {
        case kAtkRowDamage:    return kFieldDamage;
        case kAtkRowAngle:     return kFieldAngle;
        case kAtkRowKbg:       return kFieldKbg;
        case kAtkRowBkb:       return kFieldBkb;
        case kAtkRowWbkb:      return kFieldWbkb;
        case kAtkRowSize:      return kFieldSize;
        case kAtkRowBone:      return kFieldBone;
        case kAtkRowOffX:      return kFieldOffX;
        case kAtkRowOffY:      return kFieldOffY;
        case kAtkRowOffZ:      return kFieldOffZ;
        case kAtkRowHitlag:    return kFieldHitlag;
        case kAtkRowSdi:       return kFieldSdi;
        case kAtkRowShieldDmg: return kFieldShieldDmg;
        case kAtkRowRebound:   return kFieldFlags;
        case kAtkRowFrontOnly: return kFieldSpecialFlags;
        default:               return kFieldCount;
        }
    }

    inline bool studyAtkRowIsFloat(int row)
    {
        return row == kAtkRowSize || row == kAtkRowOffX || row == kAtkRowOffY || row == kAtkRowOffZ
               || row == kAtkRowHitlag || row == kAtkRowSdi;
    }

    inline bool studyAtkRowIsEditable(int row)
    {
        return row >= kAtkRowDamage && row <= kAtkRowFrontOnly;
    }

    inline bool studyAtkRowIsToggle(int row)
    {
        return row == kAtkRowRebound || row == kAtkRowFrontOnly;
    }

    inline bool studyAtkRowIsNumeric(int row)
    {
        return row >= kAtkRowDamage && row <= kAtkRowShieldDmg;
    }

    inline s32 studyAtkStepInt(int row, const HitboxStats& hb, int dir, bool coarse)
    {
        int mult = coarse ? 10 : 1;
        switch (row)
        {
        case kAtkRowDamage:    return math::clampi(hb.damage + dir * mult, 0, 999);
        case kAtkRowAngle:     return math::clampi(hb.angle + dir * (coarse ? 15 : 1), 0, 366);
        case kAtkRowKbg:       return math::clampi(static_cast<int>(hb.kbg) + dir * mult, 0, 500);
        case kAtkRowBkb:       return math::clampi(static_cast<int>(hb.bkb) + dir * mult, 0, 500);
        case kAtkRowWbkb:      return math::clampi(static_cast<int>(hb.wbkb) + dir * mult, 0, 500);
        case kAtkRowBone:      return math::clampi(static_cast<int>(hb.bone) + dir * mult, 0, 200);
        case kAtkRowShieldDmg: return math::clampi(static_cast<int>(hb.shieldDmg) + dir * mult, -50, 100);
        case kAtkRowRebound:
        {
            bool cur = (hb.flags & kAtkFlagRebound) != 0u;
            return static_cast<s32>(atkSetFlagBit(hb.flags, kAtkFlagRebound, !cur));
        }
        case kAtkRowFrontOnly:
        {
            bool cur = (hb.specialFlags & kAtkSpecFlagFrontOnly) != 0u;
            return static_cast<s32>(atkSetFlagBit(hb.specialFlags, kAtkSpecFlagFrontOnly, !cur));
        }
        default:
            return 0;
        }
    }

    inline float studyAtkStepFloat(int row, const HitboxStats& hb, int dir, bool coarse)
    {
        float d = static_cast<float>(dir);
        switch (row)
        {
        case kAtkRowSize:
            return math::clampf(hb.size + d * (coarse ? 2.5f : 0.5f), 0.0f, 50.0f);
        case kAtkRowOffX:
            return math::clampf(hb.offsetX + d * (coarse ? 2.5f : 0.5f), -50.0f, 50.0f);
        case kAtkRowOffY:
            return math::clampf(hb.offsetY + d * (coarse ? 2.5f : 0.5f), -50.0f, 50.0f);
        case kAtkRowOffZ:
            return math::clampf(hb.offsetZ + d * (coarse ? 2.5f : 0.5f), -50.0f, 50.0f);
        case kAtkRowHitlag:
            return math::clampf(hb.hitlagMult + d * (coarse ? 0.5f : 0.1f), 0.0f, 4.0f);
        case kAtkRowSdi:
            return math::clampf(hb.sdiMult + d * (coarse ? 0.5f : 0.1f), -2.0f, 4.0f);
        default:
            return 0.0f;
        }
    }

    inline void studyAtkFormatValue(int row, const HitboxStats& hb, bool hasHitbox, bool confirmResetMove,
                                    bool confirmResetAll, bool isWiimote, u16 dirtyCount, char* out, int cap)
    {
        if (out == NULL || cap <= 0) return;
        const char* confirmLbl = isWiimote ? "2: Confirm" : "A: Confirm";
        if (row == kAtkRowResetMove)
        {
            if (confirmResetMove)
            {
                snprintf(out, cap, "%s", confirmLbl);
            }
            else
            {
                out[0] = '\0';
            }
            return;
        }
        if (row == kAtkRowResetAll)
        {
            if (confirmResetAll)
            {
                snprintf(out, cap, "%s", confirmLbl);
            }
            else if (dirtyCount > 0u)
            {
                snprintf(out, cap, "%u Edited", static_cast<unsigned>(dirtyCount));
            }
            else
            {
                snprintf(out, cap, "Clean");
            }
            return;
        }
        if (row >= kAtkRowUndo)
        {
            out[0] = '\0';
            return;
        }
        if (!hasHitbox)
        {
            snprintf(out, cap, "--");
            return;
        }
        AtkField f = studyAtkRowToField(row);
        u8 argIdx = atkFieldArgIdx(f);
        if (row == kAtkRowFrontOnly && hb.isSpecial == 0u)
        {
            snprintf(out, cap, "N/A");
            return;
        }
        if (argIdx < 15u && (hb.varMask & static_cast<u16>(1u << argIdx)) != 0u)
        {
            snprintf(out, cap, "VAR");
            return;
        }
        switch (row)
        {
        case kAtkRowDamage:    snprintf(out, cap, "%d%%", static_cast<int>(hb.damage)); break;
        case kAtkRowAngle:
            if (hb.angle == 361) snprintf(out, cap, "361 (Sakurai)");
            else snprintf(out, cap, "%d deg", static_cast<int>(hb.angle));
            break;
        case kAtkRowKbg:       snprintf(out, cap, "%u", static_cast<unsigned>(hb.kbg)); break;
        case kAtkRowBkb:       snprintf(out, cap, "%u", static_cast<unsigned>(hb.bkb)); break;
        case kAtkRowWbkb:      snprintf(out, cap, "%u", static_cast<unsigned>(hb.wbkb)); break;
        case kAtkRowSize:      snprintf(out, cap, "%.1f", static_cast<double>(hb.size)); break;
        case kAtkRowBone:      snprintf(out, cap, "%u", static_cast<unsigned>(hb.bone)); break;
        case kAtkRowOffX:      snprintf(out, cap, "%.1f", static_cast<double>(hb.offsetX)); break;
        case kAtkRowOffY:      snprintf(out, cap, "%.1f", static_cast<double>(hb.offsetY)); break;
        case kAtkRowOffZ:      snprintf(out, cap, "%.1f", static_cast<double>(hb.offsetZ)); break;
        case kAtkRowHitlag:    snprintf(out, cap, "%.1fx", static_cast<double>(hb.hitlagMult)); break;
        case kAtkRowSdi:       snprintf(out, cap, "%.1fx", static_cast<double>(hb.sdiMult)); break;
        case kAtkRowShieldDmg: snprintf(out, cap, "%+d", static_cast<int>(hb.shieldDmg)); break;
        case kAtkRowRebound:   snprintf(out, cap, (hb.flags & kAtkFlagRebound) != 0u ? "On" : "Off"); break;
        case kAtkRowFrontOnly: snprintf(out, cap, (hb.specialFlags & kAtkSpecFlagFrontOnly) != 0u ? "On" : "Off"); break;
        default: out[0] = '\0'; break;
        }
    }

    // ---- Base32 Share Code Keypad & Line Wrapping (Real Wii + Dolphin) ------

    enum {
        kShareKeypadCols = 8,
        kShareKeypadRows = 5, // 4 rows x 8 Crockford Base32 chars (32 total) + 1 action row (Back / Clear / Apply)
        kShareKeypadCharCount = 32,
        kShareKeypadActionBack = 32,
        kShareKeypadActionClear = 33,
        kShareKeypadActionApply = 34,
        kShareKeypadCellCount = 35,
        kShareInputCap = storage::kShareMaxCodeChars
    };

    static inline char studyShareKeypadChar(int idx)
    {
        static const char kAlpha[32] = {
            '0', '1', '2', '3', '4', '5', '6', '7',
            '8', '9', 'A', 'B', 'C', 'D', 'E', 'F',
            'G', 'H', 'J', 'K', 'M', 'N', 'P', 'Q',
            'R', 'S', 'T', 'V', 'W', 'X', 'Y', 'Z'
        };
        return (idx >= 0 && idx < 32) ? kAlpha[idx] : '\0';
    }

    // Appends one Crockford Base32 symbol into `buf`, auto-inserting '-' every 4 chars.
    inline bool studyShareAppendChar(char* buf, int cap, char ch)
    {
        if (buf == NULL || cap < 2 || ch == '\0') return false;
        int len = static_cast<int>(strlen(buf));
        int rawChars = 0;
        for (int i = 0; i < len; i++)
        {
            if (buf[i] != '-') rawChars++;
        }
        bool needDash = (rawChars > 0 && (rawChars & 3) == 0);
        int need = needDash ? 2 : 1;
        if (len + need >= cap) return false;
        if (needDash) buf[len++] = '-';
        buf[len++] = ch;
        buf[len] = '\0';
        return true;
    }

    // Removes the last symbol (and any trailing auto-hyphen) from `buf`.
    inline bool studyShareBackspace(char* buf)
    {
        if (buf == NULL) return false;
        int len = static_cast<int>(strlen(buf));
        if (len <= 0) return false;
        len--;
        while (len > 0 && buf[len - 1] == '-')
        {
            len--;
        }
        buf[len] = '\0';
        return true;
    }

    // Formats a non-squeezed trailing tail window (e.g. "...XXXX-XXXX") when `src`
    // exceeds `maxChars` so the keypad input bar stays full-scale at 480i CRT.
    inline void studyFormatTailWindow(const char* src, int maxChars, char* out, int cap)
    {
        if (out == NULL || cap <= 0) return;
        if (src == NULL || src[0] == '\0')
        {
            out[0] = '\0';
            return;
        }
        int limit = (maxChars < cap - 1) ? maxChars : (cap - 1);
        if (limit < 4)
        {
            out[0] = '\0';
            return;
        }
        int len = static_cast<int>(strlen(src));
        if (len <= limit)
        {
            memcpy(out, src, static_cast<size_t>(len + 1));
            return;
        }
        int tail = limit - 3;
        out[0] = '.';
        out[1] = '.';
        out[2] = '.';
        memcpy(out + 3, src + (len - tail), static_cast<size_t>(tail));
        out[3 + tail] = '\0';
    }

    // Strips `#` comments and whitespace, joining valid Base32/hyphen characters
    // across multi-line wrapped SD text files (`share_import.txt`).
    inline int studyExtractShareCodeText(const char* src, int srcLen, char* out, int outCap)
    {
        if (src == NULL || out == NULL || srcLen <= 0 || outCap <= 1)
        {
            if (out != NULL && outCap > 0) out[0] = '\0';
            return 0;
        }
        int pos = 0;
        bool inComment = false;
        for (int i = 0; i < srcLen && pos < outCap - 1; i++)
        {
            char c = src[i];
            if (c == '\0') break;
            if (c == '\r' || c == '\n')
            {
                inComment = false;
                continue;
            }
            if (inComment)
            {
                continue;
            }
            if (c == '#')
            {
                inComment = true;
                continue;
            }
            if (c == '-' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
            {
                out[pos++] = c;
            }
        }
        out[pos] = '\0';
        return pos;
    }

    inline const char* studyShareErrText(storage::ShareCodeResult r)
    {
        switch (r)
        {
        case storage::kShareOk:                     return "Code valid";
        case storage::kShareErrBadChar:             return "Invalid character";
        case storage::kShareErrBadPadding:          return "Bad code length";
        case storage::kShareErrTruncated:           return "Code incomplete";
        case storage::kShareErrBadMagic:            return "Not a P+TMM code";
        case storage::kShareErrUnsupportedVersion:  return "Unsupported version";
        case storage::kShareErrBadCrc:              return "Checksum mismatch";
        case storage::kShareErrBadRle:              return "Corrupt payload";
        case storage::kShareErrBadPayload:          return "Invalid payload";
        default:                                    return "Code error";
        }
    }

    // Splits `code` cleanly on group boundaries (`maxPerLine` chars, e.g. 49 = ten 4-char groups)
    // for zero-clip rendering in both 16:9 and 4:3. Returns number of lines populated and
    // optionally reports how many trailing non-separator characters were omitted past `maxLines`.
    inline int studyWrapCodeLines(const char* code, int maxPerLine, char lines[][52], int maxLines,
                                  int* outHiddenChars = NULL)
    {
        if (outHiddenChars != NULL) *outHiddenChars = 0;
        if (code == NULL || lines == NULL || maxLines <= 0 || maxPerLine <= 4) return 0;
        int cap = maxPerLine < 51 ? maxPerLine : 51;
        int len = static_cast<int>(strlen(code));
        int at = 0;
        int count = 0;
        while (at < len && count < maxLines)
        {
            while (at < len && (code[at] == '-' || code[at] == ' ')) at++;
            if (at >= len) break;
            int rem = len - at;
            int take = rem;
            if (take > cap)
            {
                take = cap;
                for (int k = take; k > 4; k--)
                {
                    if (code[at + k] == '-')
                    {
                        take = k;
                        break;
                    }
                }
            }
            memcpy(lines[count], code + at, static_cast<size_t>(take));
            lines[count][take] = '\0';
            count++;
            at += take;
        }
        if (outHiddenChars != NULL)
        {
            int hidden = 0;
            for (int k = at; k < len; k++)
            {
                if (code[k] != '-' && code[k] != ' ') hidden++;
            }
            *outHiddenChars = hidden;
        }
        return count;
    }

    struct StudyShareApplyHooks {
        void (*applyPercent)(int side);
        void (*osdSettingsChanged)();
        void (*controlledByChanged)();
        void (*stageOptionsChanged)();
        void (*characterLabChanged)();
        void (*codeMenuSync)();
    };

    // Imports a Lab Share Code into `live` (preserving user-local offlineVersus
    // and frameAdvance toggles) and invokes every live runtime sync hook when
    // one or more sections applied cleanly.
    inline storage::ShareCodeResult studyApplyShareCodeWithSync(const char* code, main::Settings& live,
                                                                main::Settings& backup,
                                                                storage::ShareCodeScratch& scratch,
                                                                storage::ShareCodeStats& stats,
                                                                const StudyShareApplyHooks& hooks)
    {
        const u8 prevOfflineVs = live.general.offlineVersus;
        const u8 prevFrameAdv = live.general.frameAdvance;
        backup = live;
        storage::ShareCodeResult ar = storage::applyShareCode(
            code, live, kStudyShareAllowedMask, scratch, &stats, &backup);
        live.general.offlineVersus = prevOfflineVs;
        live.general.frameAdvance = prevFrameAdv;
        if (ar == storage::kShareOk && stats.appliedMask != 0u)
        {
            if (hooks.applyPercent != NULL)
            {
                hooks.applyPercent(main::kSideHuman);
                hooks.applyPercent(main::kSideCpu);
            }
            if (hooks.osdSettingsChanged != NULL) hooks.osdSettingsChanged();
            if (hooks.controlledByChanged != NULL) hooks.controlledByChanged();
            if (hooks.stageOptionsChanged != NULL) hooks.stageOptionsChanged();
            if (hooks.characterLabChanged != NULL) hooks.characterLabChanged();
            if (hooks.codeMenuSync != NULL) hooks.codeMenuSync();
        }
        return ar;
    }
}
}
