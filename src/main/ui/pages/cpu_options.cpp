#include "main/cpu/actions.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/lab.h"
#include "main/savestate/settings.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

#include <cstdio>
#include <string.h>

#define NA TM_UNAVAILABLE_LABEL

namespace tm {
namespace ui {
namespace pages {
    static void cpuPercent()
    {
        lab::applyPercent(main::kSideCpu);
    }

#ifdef __MWERKS__
#pragma force_active on
#pragma dont_inline on
#endif
    bool cpuLabControl()
    {
        return main::settings().cpu.options.control == cpu::kControlLab;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#pragma force_active reset
#endif

#ifdef __MWERKS__
    extern const char* kTdiLabels = NULL;
    extern const char* kCounterGround = NULL;
    extern const char* kCounterAir = NULL;
    extern const char* kCounterShield = NULL;
#else
    TM_LABELS_BEGIN(kControl) TM_L("Lab") TM_L("Vanilla") TM_LABELS_END
    TM_LABELS_EXTERN_BEGIN(kTdiLabels, cpu::kTdiCount)
        TM_L("Random") TM_L("In") TM_L("Out") TM_L("Survival") TM_L("None") TM_L("Combo")
        TM_L("Slight Random") TM_L("Slight Away") TM_L("Down & Away") TM_L("Custom")
    TM_LABELS_END
    TM_LABELS_ASSERT(kTdiLabels, cpu::kTdiCount, tm_tdi_labels_match);
    TM_LABELS_BEGIN(kSdiDirection)
        TM_L("Auto") TM_L("Random") TM_L("Away") TM_L("Toward") TM_L("Left") TM_L("Right") TM_L("Up") TM_L("Down")
    TM_LABELS_END
    TM_LABELS_BEGIN(kAsdi)
        TM_L("Auto") TM_L("Away") TM_L("Toward") TM_L("Left") TM_L("Right") TM_L("Up") TM_L("Down")
    TM_LABELS_END
    TM_LABELS_BEGIN(kBehavior)
        TM_L("Stand") TM_L("Shield") TM_L("Crouch") TM_L("Jump") TM_L("Powershield")
    TM_LABELS_END
    TM_LABELS_BEGIN(kThreatTriggers)
        TM_L("Off") TM_L("Approach Poke") TM_L("Burst Dash") TM_L("Anti-Air Jump") TM_L("Ledge Trap")
    TM_LABELS_END
    TM_LABELS_ASSERT(kControl, 2, tm_control_match);
    TM_LABELS_ASSERT(kSdiDirection, 8, tm_sdi_dir_match);
    TM_LABELS_ASSERT(kAsdi, 7, tm_asdi_match);
    TM_LABELS_ASSERT(kBehavior, 5, tm_behavior_match);
    TM_LABELS_ASSERT(kThreatTriggers, main::kThreatTrigCount, tm_threat_triggers_match);

#define TM_PLAY_SLOT_LABELS_P \
    TM_L("Slot 1") TM_L("Slot 2") TM_L("Slot 3") TM_L("Slot 4") TM_L("Slot 5") TM_L("Slot 6") TM_L("Random Slot")
#define TM_PLAY_SLOT_EXT_P \
    TM_L("Slot 7") TM_L("Slot 8") TM_L("Slot 9") TM_L("Slot 10") TM_L("Slot 11") TM_L("Slot 12")
#define DJC_M NA
#define FLT_M NA
#define TM_DJC_LABELS_P \
    TM_L(DJC_M "DJC Nair") TM_L(DJC_M "DJC Fair") TM_L(DJC_M "DJC Bair") TM_L(DJC_M "DJC Uair") TM_L(DJC_M "DJC Dair")
#define TM_FLOAT_LABELS_P \
    TM_L(FLT_M "Float Nair") TM_L(FLT_M "Float Fair") TM_L(FLT_M "Float Bair") TM_L(FLT_M "Float Uair") TM_L(FLT_M "Float Dair")
#define TM_SHFFL_LABELS_P TM_L("SHFFL Nair") TM_L("SHFFL Fair") TM_L("SHFFL Bair") TM_L("SHFFL Uair") TM_L("SHFFL Dair")
#define TM_FFL_LABELS_P TM_L("FFL Nair") TM_L("FFL Fair") TM_L("FFL Bair") TM_L("FFL Uair") TM_L("FFL Dair")

    // Indexed to match cpu/actions.cpp action tables.
    const char* kCounterGround[kCounterGroundSize] = {
        TM_L("None") TM_L("Spotdodge") TM_L("Shield") TM_L("Grab") TM_L("Up B") TM_L("Side B Toward")
        TM_L("Down B") TM_L("Neutral B") TM_L("U-Smash") TM_L("D-Smash") TM_L("F-Smash")
        TM_L("Roll Away") TM_L("Roll Toward") TM_L("Jab") TM_L("F-Tilt") TM_L("U-Tilt") TM_L("D-Tilt")
        TM_L("Dash Attack") TM_L("Short Hop") TM_L("Full Hop") TM_L("Wavedash Away") TM_L("Wavedash Toward")
        TM_L("Wavedash Down") TM_L("Dashback") TM_L("Dash Through") TM_PLAY_SLOT_LABELS_P TM_L("Side B Away")
        TM_L("Roll Random") TM_L("SH Nair") TM_L("SH Fair") TM_L("SH Bair") TM_L("SH Uair") TM_L("SH Dair")
        TM_L(NA "Random Custom") TM_L("Random") TM_DJC_LABELS_P TM_FLOAT_LABELS_P TM_SHFFL_LABELS_P
        TM_L("Custom Mix") TM_PLAY_SLOT_EXT_P
    };
    TM_LABELS_EXTERN_BEGIN(kCounterAir, kCounterAirSize)
        TM_L("None") TM_L("Airdodge") TM_L("Jump Away") TM_L("Jump Toward") TM_L("Jump Neutral")
        TM_L("Up B Away") TM_L("Up B Toward") TM_L("Neutral B") TM_L("Side B Away") TM_L("Side B Toward")
        TM_L("Down B") TM_L("Nair") TM_L("Fair") TM_L("Bair") TM_L("Uair") TM_L("Dair")
        TM_L("Tumble Fastfall") TM_L("Wiggle Fastfall")
        TM_PLAY_SLOT_LABELS_P TM_L(NA "Random Custom") TM_L("Random") TM_FFL_LABELS_P TM_L("Custom Mix") TM_PLAY_SLOT_EXT_P
    TM_LABELS_END
    TM_LABELS_ASSERT(kCounterAir, kCounterAirSize, tm_counter_air_match);
    const char* kCounterShield[kCounterShieldSize] = {
        TM_L("None") TM_L("Grab") TM_L("Short Hop") TM_L("Full Hop") TM_L("Spotdodge") TM_L("Roll Away")
        TM_L("Roll Toward") TM_L("Up B") TM_L("Side B Away") TM_L("Side B Toward")
        TM_L("Down B") TM_L("Neutral B") TM_L("U-Smash")
        TM_L("SH Nair") TM_L("SH Fair") TM_L("SH Bair") TM_L("SH Uair")
        TM_L("SH Dair") TM_L("Wavedash Away")
        TM_PLAY_SLOT_LABELS_P TM_L("Wavedash Toward") TM_L("Wavedash Down") TM_L("Roll Random")
        TM_L(NA "Random Custom") TM_L("Random") TM_DJC_LABELS_P TM_FLOAT_LABELS_P TM_SHFFL_LABELS_P
        TM_L("Custom Mix") TM_PLAY_SLOT_EXT_P
    };
#undef DJC_M
#undef FLT_M
#undef TM_PLAY_SLOT_LABELS_P
#undef TM_PLAY_SLOT_EXT_P
#undef TM_DJC_LABELS_P
#undef TM_FLOAT_LABELS_P
#undef TM_SHFFL_LABELS_P
#undef TM_FFL_LABELS_P
#endif

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static int activeCpuKind()
    {
        game::FighterRef ref;
        return game::findFighter(true, ref) ? cpu::fighterKind(ref.entryId) : -1;
    }

    static u8 cpuTechMask()
    {
        int kind = activeCpuKind();
        static const cpu::Action kDjcProbe = {NULL, cpu::kForDjc, 0};
        static const cpu::Action kFloatProbe = {NULL, cpu::kForFloat, 0};
        return static_cast<u8>((cpu::fitsKind(&kDjcProbe, kind) ? 1 : 0)
                               | (cpu::fitsKind(&kFloatProbe, kind) ? 2 : 0));
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

#pragma dont_inline on
    bool counterLabels()
    {
#ifdef __MWERKS__
        g_counterAvailMask = cpuTechMask();
#else
        int kind = activeCpuKind();
        static const char** const kLists[2] = {kCounterGround, kCounterShield};
        for (int k = 0; k < 2; k++)
        {
            int list = k == 0 ? cpu::kListGround : cpu::kListShield;
            for (int i = 0; i < cpu::actionCount(list); i++)
            {
                const cpu::Action* a = cpu::action(list, i);
                if (a == NULL || (a->flags & (cpu::kForDjc | cpu::kForFloat)) == 0)
                {
                    continue;
                }
                const char*& label = kLists[k][i];
                bool grey = label[0] == TM_UNAVAILABLE_LABEL[0];
                if (grey == cpu::fitsKind(a, kind))
                {
                    label += grey ? 1 : -1;
                }
            }
        }
#endif
        return cpuLabControl();
    }
#pragma dont_inline reset

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kInfiniteShields) TM_L("Off") TM_L("Until Hit") TM_L("On") TM_LABELS_END
    TM_LABELS_BEGIN(kShieldSizes) TM_L("Full") TM_L("75%") TM_L("50%") TM_L("25%") TM_LABELS_END
    TM_LABELS_BEGIN(kShieldAngle) TM_L("Neutral") TM_L("Up") TM_L("Toward") TM_L("Down") TM_L("Away") TM_LABELS_END
    TM_LABELS_BEGIN(kGrabEscape) TM_L("None") TM_L("Medium") TM_L("High") TM_L("Max") TM_LABELS_END
    TM_LABELS_BEGIN(kGrabRelease) TM_L("Grounded") TM_L("Airborne") TM_LABELS_END
    TM_LABELS_BEGIN(kControlledBy) TM_L("Off") TM_L("Port 2") TM_L("Port 3") TM_L("Port 4") TM_L("Port 1") TM_LABELS_END
    TM_LABELS_BEGIN(kRecovery) TM_L("P+ AI") TM_L("Game AI") TM_L("Off") TM_LABELS_END
    TM_LABELS_BEGIN(kLedgeOption) TM_L("Default") TM_L("Neutral") TM_L("Roll") TM_L("Attack") TM_L("Jump") TM_L("Drop") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kAdaptiveMode) TM_L(TM_UNAVAILABLE_LABEL "Off") TM_L("Track") TM_L("Adaptive") TM_LABELS_END
    TM_LABELS_BEGIN(kShfflTiming) TM_L("Frame-Perfect") TM_L("Early") TM_L("Normal") TM_L("Late") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kShieldTiming) TM_L("Full Move") TM_L("First Gap") TM_LABELS_END
    TM_LABELS_BEGIN(kCounterModes)
        TM_L("Off") TM_L("Single Action") TM_L("Custom Mix") TM_L("Per-Hit") TM_L("Adaptive")
    TM_LABELS_END
    TM_LABELS_ASSERT(kInfiniteShields, 3, tm_inf_sh_match);
    TM_LABELS_ASSERT(kShieldSizes, 4, tm_sh_size_match);
    TM_LABELS_ASSERT(kShieldAngle, 5, tm_sh_ang_match);
    TM_LABELS_ASSERT(kGrabEscape, 4, tm_grab_esc_match);
    TM_LABELS_ASSERT(kGrabRelease, 2, tm_grab_rel_match);
    TM_LABELS_ASSERT(kControlledBy, 5, tm_ctrl_by_match);
    TM_LABELS_ASSERT(kRecovery, 3, tm_rec_match);
    TM_LABELS_ASSERT(kLedgeOption, 7, tm_ledge_opt_match);
    TM_LABELS_ASSERT(kAdaptiveMode, 3, tm_adapt_match);
    TM_LABELS_ASSERT(kShfflTiming, 5, tm_shffl_match);
    TM_LABELS_ASSERT(kShieldTiming, 2, tm_sh_time_match);
    TM_LABELS_ASSERT(kCounterModes, 5, tm_ctr_mode_match);
#endif

    enum CounterMode {
        kCtrModeOff = 0,
        kCtrModeSingle = 1,
        kCtrModePool = 2,
        kCtrModePerHit = 3,
        kCtrModeAdaptive = 4,
        kCtrModeCount = 5
    };
    TM_STATIC_ASSERT(kCounterModeScratchOffset < kScratchBytes, tm_counter_mode_scratch_fits);
    static u8 s_lastDerivedCtrMode = 0xFFu;

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool hasAnyPerHitRule(const cpu::CpuTables& t)
    {
        for (int h = 0; h < cpu::kAdvancedHits; h++)
        {
            if (t.hits[h].logic != cpu::kLogicDefault)
            {
                return true;
            }
        }
        return false;
    }

    static bool allCountersPool(const cpu::CpuOptions& c)
    {
        const u8* ctr = &c.counterGround;
        for (int list = 0; list < 3; list++)
        {
            if (cpu::actionKind(list, ctr[list]) != cpu::kActionCustomPool)
            {
                return false;
            }
        }
        return true;
    }

    static u8 deriveCounterMode()
    {
        const main::Settings& s = main::settings();
        if (s.comboTrainer.enabled != 0 && s.comboTrainer.recoveryTrainer == 0)
        {
            u8 esc = s.comboTrainer.postHitstunEscape;
            if (esc == main::kComboEscapeNone)
            {
                return kCtrModeOff;
            }
            if (esc == main::kComboEscapeCustomPool)
            {
                return kCtrModePool;
            }
            if (esc != main::kComboEscapeCounter)
            {
                return kCtrModeSingle;
            }
        }
        const cpu::CpuOptions& c = s.cpu.options;
        if (c.adaptiveMode != cpu::kAdaptiveOff)
        {
            return kCtrModeAdaptive;
        }
        // multiReversal byte acts as perHitPaused (0 = active, 1 = bypassed without wiping hits[]).
        if (c.multiReversal == 0 && hasAnyPerHitRule(s.cpuTables))
        {
            return kCtrModePerHit;
        }
        if (allCountersPool(c))
        {
            return kCtrModePool;
        }
        return (c.counterGround | c.counterAir | c.counterShield) == 0 ? kCtrModeOff : kCtrModeSingle;
    }

    static u8 activeCounterMode()
    {
        u8 derived = deriveCounterMode();
        u8& slot = menuScratch()[kCounterModeScratchOffset];
        const main::Settings& s = main::settings();
        // The only legitimate transient scratch divergence from derived is when the user
        // selects Per-Hit before adding their first hit rule (multiReversal == 0).
        bool pendingEmptyPerHit =
            slot == kCtrModePerHit && s.cpu.options.multiReversal == 0
            && !hasAnyPerHitRule(s.cpuTables) && derived != kCtrModeAdaptive;
        if (!pendingEmptyPerHit && (s_lastDerivedCtrMode != derived || slot != derived))
        {
            slot = derived;
            s_lastDerivedCtrMode = derived;
        }
        return slot;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void restoreDefaultSingleCounters(cpu::CpuOptions& c)
    {
        if ((c.counterGround | c.counterAir | c.counterShield) == 0 || allCountersPool(c))
        {
            c.counterGround = cpu::kGroundSpotdodge;
            c.counterAir = cpu::kAirJumpNeutral;
            c.counterShield = cpu::kShieldGrab;
        }
    }

    static void counterModeChanged()
    {
        u8 mode = menuScratch()[kCounterModeScratchOffset];
        main::Settings& s = main::settings();
        cpu::CpuOptions& c = s.cpu.options;
        // Never wipe Per-Hit rules when switching away; pause them via multiReversal instead.
        c.multiReversal = (mode == kCtrModePerHit) ? 0 : 1;
        if (mode != kCtrModeAdaptive)
        {
            c.adaptiveMode = cpu::kAdaptiveOff;
        }
        else if (c.adaptiveMode == cpu::kAdaptiveOff)
        {
            c.adaptiveMode = cpu::kAdaptiveActive;
        }
        if (mode == kCtrModeOff)
        {
            c.counterGround = c.counterAir = c.counterShield = 0;
        }
        else if (mode == kCtrModePool)
        {
            c.counterGround = cpu::kGroundCustomPool;
            c.counterAir = cpu::kAirCustomPool;
            c.counterShield = cpu::kShieldCustomPool;
        }
        else if (mode == kCtrModeSingle || mode == kCtrModeAdaptive)
        {
            restoreDefaultSingleCounters(c);
        }
        if (s.comboTrainer.enabled != 0 && s.comboTrainer.recoveryTrainer == 0)
        {
            s.comboTrainer.postHitstunEscape =
                (mode == kCtrModeOff)
                    ? main::kComboEscapeNone
                    : (mode == kCtrModePool ? main::kComboEscapeCustomPool : main::kComboEscapeCounter);
        }
        s_lastDerivedCtrMode = deriveCounterMode();
    }

    static void singleCounterChanged()
    {
        main::Settings& s = main::settings();
        if (s.comboTrainer.enabled != 0 && s.comboTrainer.recoveryTrainer == 0)
        {
            const cpu::CpuOptions& c = s.cpu.options;
            s.comboTrainer.postHitstunEscape =
                (c.counterGround | c.counterAir | c.counterShield) == 0
                    ? main::kComboEscapeNone
                    : main::kComboEscapeCounter;
        }
    }

#pragma dont_inline on
    static bool cpuExtraAvailable()
    {
        return main::extraLoaded() && counterLabels();
    }

    static bool ctrModeIn(u8 mask, bool refreshLabels)
    {
        if (refreshLabels ? !counterLabels() : !cpuLabControl())
        {
            return false;
        }
        return ((1u << activeCounterMode()) & mask) != 0u;
    }
#pragma dont_inline reset

    static bool counterModeGate()
    {
        if (!cpuLabControl())
        {
            return false;
        }
        clearPoolCategoryPrime(0xFFu);
        activeCounterMode();
        return true;
    }

    static bool counterSingleRows()
    {
        return ctrModeIn(static_cast<u8>((1u << kCtrModeSingle) | (1u << kCtrModeAdaptive)), true);
    }

    static bool counterNonOff()
    {
        return ctrModeIn(static_cast<u8>(~1u), false);
    }

    static u8 cpuRecoveryMap(u8 v)
    {
        return v < 2u ? static_cast<u8>(v ^ 1u) : (v <= 2u ? v : 0u);
    }

    static bool cpuRecoveryScratchGate()
    {
        const cpu::CpuOptions& c = main::settings().cpu.options;
        menuScratch()[kCpuRecoveryScratchOffset] = cpuRecoveryMap(c.recovery);
        return c.control == cpu::kControlLab;
    }

    static void cpuRecoveryScratchChanged()
    {
        main::settings().cpu.options.recovery = cpuRecoveryMap(menuScratch()[kCpuRecoveryScratchOffset]);
    }

    static bool cpuControlScratchGate()
    {
        menuScratch()[kCpuControlScratchOffset] =
            main::settings().cpu.options.control == cpu::kControlLab ? 0u : 1u;
        return true;
    }

    static void cpuControlScratchChanged()
    {
        main::settings().cpu.options.control =
            menuScratch()[kCpuControlScratchOffset] == 0u ? cpu::kControlLab : cpu::kControlTraining;
    }

    static void cpuShieldTimingScratchChanged()
    {
        main::settings().cpu.options.shieldTiming =
            menuScratch()[kCpuShieldTimingScratchOffset] == 0u ? cpu::kShieldTimingFullMove : cpu::kShieldTimingFirstGap;
    }

    static bool counterOosTimingRow()
    {
        const cpu::CpuOptions& c = main::settings().cpu.options;
        menuScratch()[kCpuShieldTimingScratchOffset] = c.shieldTiming == cpu::kShieldTimingFullMove ? 0u : 1u;
        if (c.control != cpu::kControlLab)
        {
            return false;
        }
        u8 mode = activeCounterMode();
        return mode != kCtrModeOff && (mode != kCtrModeSingle || c.counterShield != 0);
    }

    static bool counterPoolRow()
    {
        return ctrModeIn(static_cast<u8>(1u << kCtrModePool), false);
    }

    static bool counterPerHitRow()
    {
        return ctrModeIn(static_cast<u8>(1u << kCtrModePerHit), false);
    }

    static bool counterAdaptiveRow()
    {
        if (!cpuExtraAvailable() || activeCounterMode() != kCtrModeAdaptive)
        {
            return false;
        }
        u8& am = main::settings().cpu.options.adaptiveMode;
        if (am == cpu::kAdaptiveOff)
        {
            am = cpu::kAdaptiveActive;
        }
        return true;
    }

    static bool cpuSdiActive()
    {
        const cpu::CpuOptions& c = main::settings().cpu.options;
        return c.control == cpu::kControlLab && c.sdiAmount > 0;
    }

    static bool cpuShieldHealthActive()
    {
        const cpu::CpuOptions& c = main::settings().cpu.options;
        u8 sz = c.shieldHealth >= 53 ? 0 : (c.shieldHealth >= 38 ? 1 : (c.shieldHealth >= 23 ? 2 : 3));
        menuScratch()[kShieldSizeScratchOffset] = sz;
        return c.control == cpu::kControlLab && c.infiniteShields != cpu::kShieldsOff;
    }

    static void shieldSizeChanged()
    {
        u8 sz = menuScratch()[kShieldSizeScratchOffset];
        main::settings().cpu.options.shieldHealth = static_cast<u8>(60 - 15 * (sz < 4 ? sz : 0));
    }

    static void cpuBehaviorChanged()
    {
        cpu::CpuOptions& c = main::settings().cpu.options;
        if (c.behavior == cpu::kBehaviorShield && c.infiniteShields == cpu::kShieldsUntilHit)
        {
            c.infiniteShields = cpu::kShieldsOn;
        }
    }

    static void mashOutChanged()
    {
        cpu::CpuOptions& c = main::settings().cpu.options;
        c.clatterEscape = c.grabEscape;
    }

    static bool ctrlByGate()
    {
        static const u8 kPortToIdx[5] = {0, 4, 1, 2, 3};
        const cpu::CpuOptions& c = main::settings().cpu.options;
        u8 cb = c.controlledBy;
        menuScratch()[kCtrlByScratchOffset] = cb < 5 ? kPortToIdx[cb] : 0;
        return c.control == cpu::kControlLab;
    }

    static void ctrlByScratchChanged()
    {
        static const u8 kIdxToPort[5] = {0, 2, 3, 4, 1};
        u8 idx = menuScratch()[kCtrlByScratchOffset];
        main::settings().cpu.options.controlledBy = kIdxToPort[idx < 5 ? idx : 0];
        cpu::controlledByChanged();
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool isShfflAction(int list, int idx)
    {
        const cpu::Action* a = cpu::action(list, idx);
        return a != NULL && (a->flags & (cpu::kForShffl | cpu::kForFfl)) != 0;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool poolHasShffl(int list, const u8 bits[8])
    {
        int n = cpu::actionCount(list);
        for (int i = 0; i < n && i < 64; i++)
        {
            if ((bits[i >> 3] & (1u << (i & 7))) != 0 && isShfflAction(list, i))
            {
                return true;
            }
        }
        return false;
    }

    static bool cpuShfflActive()
    {
        const main::Settings& s = main::settings();
        const cpu::CpuOptions& c = s.cpu.options;
        if (c.control != cpu::kControlLab)
        {
            return false;
        }
        const cpu::CpuTables& t = s.cpuTables;
        TM_STATIC_ASSERT(offsetof(cpu::CpuOptions, counterAir) == offsetof(cpu::CpuOptions, counterGround) + 1u
                             && offsetof(cpu::CpuOptions, counterShield)
                                    == offsetof(cpu::CpuOptions, counterGround) + 2u,
                         tm_counter_fields_contiguous);
        const u8* ctr = &c.counterGround;
        for (int list = 0; list < 3; list++)
        {
            if (isShfflAction(list, ctr[list])
                || (cpu::actionKind(list, ctr[list]) == cpu::kActionCustomPool && poolHasShffl(list, t.poolBits[list])))
            {
                return true;
            }
        }
        if (c.multiReversal == 0)
        {
            for (int h = 0; h < cpu::kAdvancedHits; h++)
            {
                if (t.hits[h].logic == cpu::kLogicCustom)
                {
                    for (int list = 0; list < 3; list++)
                    {
                        if (isShfflAction(list, t.hits[h].action[list]))
                        {
                            return true;
                        }
                    }
                }
            }
        }
        return false;
    }

    static bool cpuCustomDiActive()
    {
        const cpu::CpuOptions& c = main::settings().cpu.options;
        return c.control == cpu::kControlLab && c.tdi == cpu::kTdiCustom;
    }

    static bool cpuProximityTriggerGate()
    {
        return cpuLabControl() && lab::studyModalAvailable();
    }

#ifndef __MWERKS__
#define TM_COUNTER_CHOICE(name, f, labels, count, def)                                              \
    TM_ROW(::tm::ui::kKindChoice, TM_HALF(f), TM_FIELD(f), TM_CHOICE_LO, (count) - 1, def, name, labels, NULL, \
           counterLabels)
#define TM_CPU_FUNC(name, onSelect, label) \
    TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, name, label, onSelect, cpuLabControl)

    // Top-level CPU page: cohesive core controls + inline DI/SDI & Shield/Grab
    // Defense (zero thin subpages for high-frequency controls) + 2 deep subpages.
    static const Option kRows[] = {
        TM_INT("CPU Damage", cpu.percent, 0, 999, 0, "%d%%", cpuPercent),
        TM_TOGGLE("Lock CPU Damage", cpu.lockPercent, 0, cpuPercent),
        TM_INT("Random % on State Load", recording.randomPercent[1], 0, savestate::kMaxRandomPercent, 0, "%d%%", NULL),
        TM_ROW_CHOICE_P(0, TM_FIELD(cpu.options.behavior), 5, 0, "CPU Behavior", kBehavior, cpuBehaviorChanged,
                        cpuLabControl),
        TM_CPU_CHOICE_P("DI", cpu.options.tdi, kTdiLabels, cpu::kTdiCount, 0),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Pick DI Angle",
               lab::g_diPickLabel, lab::toggleDiStickPicker, cpuCustomDiActive),
        TM_CPU_INT("SDI Inputs", cpu.options.sdiAmount, 0, 7, 0, "%d"),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.sdiDir), 8, 0, "SDI Direction",
                        kSdiDirection, NULL, cpuSdiActive),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.dualStickSdi), 0, 1, 0,
               "Dual-Stick SDI", NULL, NULL, cpuSdiActive),
        TM_CPU_CHOICE_P("ASDI Direction", cpu.options.asdi, kAsdi, 7, 0),
        TM_MENU_IF("Counters & Reversals", P_CPU_COUNTERS, cpuLabControl),
        TM_MENU_IF("Tech & Getup", P_TECH, cpuLabControl),
        TM_CPU_CHOICE_P("Infinite Shield", cpu.options.infiniteShields, kInfiniteShields, 3, 1),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, kShieldSizeScratchOffset, 4, 0,
                        "Shield Size", kShieldSizes, shieldSizeChanged, cpuShieldHealthActive),
        TM_CPU_CHOICE_P("Shield Tilt", cpu.options.shieldAngle, kShieldAngle, 5, 0),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kCpuRecoveryScratchOffset, 3, 0, "Recovery", kRecovery,
                        cpuRecoveryScratchChanged, cpuRecoveryScratchGate),
        TM_CPU_CHOICE_P("Ledge Option", cpu.options.ledgeOption, kLedgeOption, 7, cpu::kLedgeDefault),
        TM_ROW_CHOICE_P(0, TM_FIELD(cpu.options.grabEscape), 4, 0, "Mash Out", kGrabEscape, mashOutChanged,
                        cpuLabControl),
        TM_CPU_CHOICE_P("Grab Release", cpu.options.grabRelease, kGrabRelease, 2, 0),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(inputViewerOpts.threatTrigger),
                        main::kThreatTrigCount, main::kThreatTrigOff, "Proximity Trigger", kThreatTriggers, NULL,
                        cpuProximityTriggerGate),
        TM_CPU_TOGGLE("No Knockback", cpu.options.intangible, 0),
        TM_CPU_FUNC("Move CPU", cpu::moveCpuToggle, cpu::g_moveCpuLabel),
        TM_CPU_FUNC("Freeze CPU", cpu::freezeCpuToggle, cpu::g_freezeCpuLabel),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kCpuControlScratchOffset, 2, 0, "CPU AI", kControl,
                        cpuControlScratchChanged, cpuControlScratchGate),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kCtrlByScratchOffset, 5, 0, "Human Controls CPU", kControlledBy,
                        ctrlByScratchChanged, ctrlByGate)
    };

    // CPU > Counters & Reversals (P_CPU_COUNTERS)
    static const Option kCounterRows[] = {
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kCounterModeScratchOffset, kCtrModeCount, kCtrModeSingle,
                        "Counter Mode", kCounterModes, counterModeChanged, counterModeGate),
        TM_ROW(::tm::ui::kKindChoice, TM_HALF(cpu.options.counterGround) | ::tm::ui::kFlagHideWhenDisabled,
               TM_FIELD(cpu.options.counterGround), TM_CHOICE_LO, kCounterGroundSize - 1, 1,
               "Ground Counter", kCounterGround, singleCounterChanged, counterSingleRows),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.counterAir), kCounterAirSize, 4,
                        "Air Counter", kCounterAir, singleCounterChanged, counterSingleRows),
        TM_ROW(::tm::ui::kKindChoice, TM_HALF(cpu.options.counterShield) | ::tm::ui::kFlagHideWhenDisabled,
               TM_FIELD(cpu.options.counterShield), TM_CHOICE_LO, kCounterShieldSize - 1, 1,
               "Shield Counter", kCounterShield, singleCounterChanged, counterSingleRows),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, kCpuShieldTimingScratchOffset, 2, 0,
                        "OoS Counter Timing", kShieldTiming, cpuShieldTimingScratchChanged, counterOosTimingRow),
        TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.counterDelay), 0, 99, 0,
               "Counter Delay", "%df", NULL, counterNonOff),
        TM_ROW(::tm::ui::kKindMenu, ::tm::ui::kFlagHideWhenDisabled, 0, 0, P_COUNTER_POOL, 0, "Edit Counter Mix",
               NULL, NULL, counterPoolRow),
        TM_ROW(::tm::ui::kKindMenu, ::tm::ui::kFlagHideWhenDisabled, 0, 0, P_ADVANCED_COUNTER, 0, "Per-Hit Counters",
               NULL, NULL, counterPerHitRow),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.adaptiveMode), 3, cpu::kAdaptiveOff,
                        "Adaptive CPU", kAdaptiveMode, NULL, counterAdaptiveRow),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.shfflTiming), 5, cpu::kShfflFramePerfect,
                        "SHFFL Timing", kShfflTiming, NULL, cpuShfflActive)
    };

#undef TM_CPU_FUNC
#undef TM_COUNTER_CHOICE

    extern const Page kCpuOptions = TM_PAGE("CPU", kRows);
    extern const Page kCpuCounters = TM_PAGE("Counters & Reversals", kCounterRows);
#endif

    static const char* stripMarker(const char* s)
    {
        if (s != NULL && (s[0] == TM_UNAVAILABLE_LABEL[0]
#ifdef __MWERKS__
                          || s[0] == TM_DJC_LABEL[0] || s[0] == TM_FLOAT_LABEL[0]
#endif
                          ))
        {
            return s + 1;
        }
        return s != NULL ? s : "None";
    }

    // CPU > Counters & Reversals > Custom Pools (P_COUNTER_POOL)
    TM_STATIC_ASSERT(kPoolCatScratchOffset > kCtrlByScratchOffset && kPoolCatScratchOffset < kScratchBytes,
                     tm_pool_cat_scratch_fits);

    static char s_poolCatBuf[3][16] = {"Ground (12 On)", "Air (8 On)", "Shield (10 On)"};
    static const char* const s_poolCatPtrs[3] = {s_poolCatBuf[0], s_poolCatBuf[1], s_poolCatBuf[2]};
    static u8 s_pendingPoolCat = 0xFFu;

#ifdef __MWERKS__
#pragma force_active on
#endif
    void primePoolCategory(u8 cat)
    {
        s_pendingPoolCat = cat;
    }

    void clearPoolCategoryPrime(u8 matchCat)
    {
        if (matchCat == 0xFFu || s_pendingPoolCat == matchCat)
        {
            s_pendingPoolCat = 0xFFu;
        }
    }

    u8 primedPoolCategory()
    {
        return s_pendingPoolCat;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static int activePoolCat()
    {
        u8 c = menuScratch()[kPoolCatScratchOffset];
        return c < cpu::kListCount ? static_cast<int>(c) : 0;
    }

    static int countPoolBits(const cpu::CpuTables& t, int cat, int checkKind)
    {
        const u8* bits = t.poolBits[cat];
        int total = (bits[0] & 1u) != 0 ? 1 : 0;
        int count = cpu::actionCount(cat);
        if (count > 64)
        {
            count = 64;
        }
        for (int idx = 1; idx < count; idx++)
        {
            if ((bits[idx >> 3] & (1u << (idx & 7))) != 0 && cpu::actionFor(cat, idx, checkKind) != NULL)
            {
                total++;
            }
        }
        return total;
    }

    static bool poolPageActive()
    {
        const main::Settings& s = main::settings();
        if (s.cpu.options.control != cpu::kControlLab)
        {
            return false;
        }
        if (s_pendingPoolCat < cpu::kListCount)
        {
            menuScratch()[kPoolCatScratchOffset] = s_pendingPoolCat;
            s_pendingPoolCat = 0xFFu;
        }
        int kind = activeCpuKind();
        int checkKind = kind >= 0 ? kind : cpu::kKindAny;
        static const char kPoolNames[3][8] = {"Ground", "Air", "Shield"};
        for (int c = 0; c < 3; c++)
        {
            snprintf(s_poolCatBuf[c], sizeof(s_poolCatBuf[c]), "%s (%d On)", kPoolNames[c],
                     countPoolBits(s.cpuTables, c, checkKind));
        }
        return true;
    }

    static u8 s_poolConfirmArmed = 0; // 0 = idle, 1 = Reset Mix, 2 = Clear Mix
    static char s_poolConfirmLabels[2][12];

    void clearCounterPoolConfirm()
    {
        s_poolConfirmArmed = 0;
        s_poolConfirmLabels[0][0] = '\0';
        s_poolConfirmLabels[1][0] = '\0';
    }

    static bool armOrFirePoolConfirm(int idx)
    {
        if (s_poolConfirmArmed != static_cast<u8>(idx + 1))
        {
            clearCounterPoolConfirm();
            s_poolConfirmArmed = static_cast<u8>(idx + 1);
            strcpy(s_poolConfirmLabels[idx], "A: Confirm");
            return false;
        }
        clearCounterPoolConfirm();
        return true;
    }

    static void mutateActivePool(int idx)
    {
        if (!armOrFirePoolConfirm(idx))
        {
            return;
        }
        int cat = activePoolCat();
        cpu::CpuTables& t = main::settings().cpuTables;
        if (idx == 0)
        {
            cpu::poolDefaults(cat, t.poolBits[cat]);
        }
        else
        {
            memset(t.poolBits[cat], 0, 8);
        }
        t.poolReady = 1;
    }

    static void resetActivePool()
    {
        mutateActivePool(0);
    }

    static void clearActivePool()
    {
        mutateActivePool(1);
    }

#pragma dont_inline on
    static bool poolCatIs(int cat, u8 techBit)
    {
        return cpuLabControl() && activePoolCat() == cat && (techBit == 0 || (cpuTechMask() & techBit) != 0);
    }
#pragma dont_inline reset

    static bool poolCat0() { return poolCatIs(cpu::kListGround, 0); }
    static bool poolCat1() { return poolCatIs(cpu::kListAir, 0); }
    static bool poolCat2() { return poolCatIs(cpu::kListShield, 0); }
    static bool poolCat0Djc() { return poolCatIs(cpu::kListGround, 1); }
    static bool poolCat0Float() { return poolCatIs(cpu::kListGround, 2); }
    static bool poolCat2Djc() { return poolCatIs(cpu::kListShield, 1); }
    static bool poolCat2Float() { return poolCatIs(cpu::kListShield, 2); }

#ifndef __MWERKS__
#define TM_POOL_BIT(cat, idx, def, name, gate)                                                                    \
    TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagBit | ::tm::ui::kFlagHideWhenDisabled,                           \
           TM_FIELD(cpuTables.poolBits[cat][(idx) >> 3]), (1 << ((idx) & 7)), 1, def, name, NULL, NULL, gate)

    static const Option kPoolRows[] = {
        TM_ROW(::tm::ui::kKindChoice, ::tm::ui::kFlagScratch, kPoolCatScratchOffset, 0, 2, 0,
               "Category", s_poolCatPtrs, NULL, poolPageActive),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Reset Mix", s_poolConfirmLabels[0], resetActivePool, poolPageActive),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Clear Mix", s_poolConfirmLabels[1], clearActivePool, poolPageActive),
        // Ground Pool (52 entries; indices match kGround in actions.cpp)
        TM_POOL_BIT(0, 0, 0, "Do Nothing", poolCat0),
        TM_POOL_BIT(0, 1, 1, "Spotdodge", poolCat0),
        TM_POOL_BIT(0, 2, 1, "Shield", poolCat0),
        TM_POOL_BIT(0, 3, 1, "Grab", poolCat0),
        TM_POOL_BIT(0, 4, 0, "Up B", poolCat0),
        TM_POOL_BIT(0, 5, 0, "Side B Toward", poolCat0),
        TM_POOL_BIT(0, 32, 0, "Side B Away", poolCat0),
        TM_POOL_BIT(0, 6, 0, "Down B", poolCat0),
        TM_POOL_BIT(0, 7, 0, "Neutral B", poolCat0),
        TM_POOL_BIT(0, 8, 0, "U-Smash", poolCat0),
        TM_POOL_BIT(0, 9, 0, "D-Smash", poolCat0),
        TM_POOL_BIT(0, 10, 0, "F-Smash", poolCat0),
        TM_POOL_BIT(0, 11, 1, "Roll Away", poolCat0),
        TM_POOL_BIT(0, 12, 1, "Roll Toward", poolCat0),
        TM_POOL_BIT(0, 13, 1, "Jab", poolCat0),
        TM_POOL_BIT(0, 14, 1, "F-Tilt", poolCat0),
        TM_POOL_BIT(0, 15, 1, "U-Tilt", poolCat0),
        TM_POOL_BIT(0, 16, 1, "D-Tilt", poolCat0),
        TM_POOL_BIT(0, 17, 0, "Dash Attack", poolCat0),
        TM_POOL_BIT(0, 18, 1, "Short Hop", poolCat0),
        TM_POOL_BIT(0, 19, 0, "Full Hop", poolCat0),
        TM_POOL_BIT(0, 20, 1, "Wavedash Away", poolCat0),
        TM_POOL_BIT(0, 21, 0, "Wavedash Toward", poolCat0),
        TM_POOL_BIT(0, 22, 0, "Wavedash Down", poolCat0),
        TM_POOL_BIT(0, 23, 1, "Dashback", poolCat0),
        TM_POOL_BIT(0, 24, 0, "Dash Through", poolCat0),
        TM_POOL_BIT(0, 34, 0, "SH Nair", poolCat0),
        TM_POOL_BIT(0, 35, 0, "SH Fair", poolCat0),
        TM_POOL_BIT(0, 36, 0, "SH Bair", poolCat0),
        TM_POOL_BIT(0, 37, 0, "SH Uair", poolCat0),
        TM_POOL_BIT(0, 38, 0, "SH Dair", poolCat0),
        TM_POOL_BIT(0, 51, 0, "SHFFL Nair", poolCat0),
        TM_POOL_BIT(0, 52, 0, "SHFFL Fair", poolCat0),
        TM_POOL_BIT(0, 53, 0, "SHFFL Bair", poolCat0),
        TM_POOL_BIT(0, 54, 0, "SHFFL Uair", poolCat0),
        TM_POOL_BIT(0, 55, 0, "SHFFL Dair", poolCat0),
        TM_POOL_BIT(0, 41, 0, "DJC Nair", poolCat0Djc),
        TM_POOL_BIT(0, 42, 0, "DJC Fair", poolCat0Djc),
        TM_POOL_BIT(0, 43, 0, "DJC Bair", poolCat0Djc),
        TM_POOL_BIT(0, 44, 0, "DJC Uair", poolCat0Djc),
        TM_POOL_BIT(0, 45, 0, "DJC Dair", poolCat0Djc),
        TM_POOL_BIT(0, 46, 0, "Float Nair", poolCat0Float),
        TM_POOL_BIT(0, 47, 0, "Float Fair", poolCat0Float),
        TM_POOL_BIT(0, 48, 0, "Float Bair", poolCat0Float),
        TM_POOL_BIT(0, 49, 0, "Float Uair", poolCat0Float),
        TM_POOL_BIT(0, 50, 0, "Float Dair", poolCat0Float),
        TM_POOL_BIT(0, 25, 0, "Slot 1", poolCat0),
        TM_POOL_BIT(0, 26, 0, "Slot 2", poolCat0),
        TM_POOL_BIT(0, 27, 0, "Slot 3", poolCat0),
        TM_POOL_BIT(0, 28, 0, "Slot 4", poolCat0),
        TM_POOL_BIT(0, 29, 0, "Slot 5", poolCat0),
        TM_POOL_BIT(0, 30, 0, "Slot 6", poolCat0),
        TM_POOL_BIT(0, 57, 0, "Slot 7", poolCat0),
        TM_POOL_BIT(0, 58, 0, "Slot 8", poolCat0),
        TM_POOL_BIT(0, 59, 0, "Slot 9", poolCat0),
        TM_POOL_BIT(0, 60, 0, "Slot 10", poolCat0),
        TM_POOL_BIT(0, 61, 0, "Slot 11", poolCat0),
        TM_POOL_BIT(0, 62, 0, "Slot 12", poolCat0),
        // Air Pool (35 entries; indices match kAir in actions.cpp)
        TM_POOL_BIT(1, 0, 0, "Do Nothing", poolCat1),
        TM_POOL_BIT(1, 1, 1, "Airdodge", poolCat1),
        TM_POOL_BIT(1, 2, 1, "Jump Away", poolCat1),
        TM_POOL_BIT(1, 3, 1, "Jump Toward", poolCat1),
        TM_POOL_BIT(1, 4, 0, "Jump Neutral", poolCat1),
        TM_POOL_BIT(1, 5, 0, "Up B Away", poolCat1),
        TM_POOL_BIT(1, 6, 0, "Up B Toward", poolCat1),
        TM_POOL_BIT(1, 7, 0, "Neutral B", poolCat1),
        TM_POOL_BIT(1, 8, 0, "Side B Away", poolCat1),
        TM_POOL_BIT(1, 9, 0, "Side B Toward", poolCat1),
        TM_POOL_BIT(1, 10, 0, "Down B", poolCat1),
        TM_POOL_BIT(1, 11, 1, "Nair", poolCat1),
        TM_POOL_BIT(1, 12, 1, "Fair", poolCat1),
        TM_POOL_BIT(1, 13, 1, "Bair", poolCat1),
        TM_POOL_BIT(1, 14, 1, "Uair", poolCat1),
        TM_POOL_BIT(1, 15, 1, "Dair", poolCat1),
        TM_POOL_BIT(1, 27, 0, "FFL Nair", poolCat1),
        TM_POOL_BIT(1, 28, 0, "FFL Fair", poolCat1),
        TM_POOL_BIT(1, 29, 0, "FFL Bair", poolCat1),
        TM_POOL_BIT(1, 30, 0, "FFL Uair", poolCat1),
        TM_POOL_BIT(1, 31, 0, "FFL Dair", poolCat1),
        TM_POOL_BIT(1, 16, 0, "Tumble Fastfall", poolCat1),
        TM_POOL_BIT(1, 17, 0, "Wiggle Fastfall", poolCat1),
        TM_POOL_BIT(1, 18, 0, "Slot 1", poolCat1),
        TM_POOL_BIT(1, 19, 0, "Slot 2", poolCat1),
        TM_POOL_BIT(1, 20, 0, "Slot 3", poolCat1),
        TM_POOL_BIT(1, 21, 0, "Slot 4", poolCat1),
        TM_POOL_BIT(1, 22, 0, "Slot 5", poolCat1),
        TM_POOL_BIT(1, 23, 0, "Slot 6", poolCat1),
        TM_POOL_BIT(1, 33, 0, "Slot 7", poolCat1),
        TM_POOL_BIT(1, 34, 0, "Slot 8", poolCat1),
        TM_POOL_BIT(1, 35, 0, "Slot 9", poolCat1),
        TM_POOL_BIT(1, 36, 0, "Slot 10", poolCat1),
        TM_POOL_BIT(1, 37, 0, "Slot 11", poolCat1),
        TM_POOL_BIT(1, 38, 0, "Slot 12", poolCat1),
        // Shield Pool (49 entries; indices match kShieldList in actions.cpp)
        TM_POOL_BIT(2, 0, 0, "Do Nothing", poolCat2),
        TM_POOL_BIT(2, 1, 1, "Grab", poolCat2),
        TM_POOL_BIT(2, 2, 1, "Short Hop", poolCat2),
        TM_POOL_BIT(2, 3, 0, "Full Hop", poolCat2),
        TM_POOL_BIT(2, 4, 1, "Spotdodge", poolCat2),
        TM_POOL_BIT(2, 5, 1, "Roll Away", poolCat2),
        TM_POOL_BIT(2, 6, 1, "Roll Toward", poolCat2),
        TM_POOL_BIT(2, 7, 1, "Up B", poolCat2),
        TM_POOL_BIT(2, 8, 0, "Side B Away", poolCat2),
        TM_POOL_BIT(2, 9, 0, "Side B Toward", poolCat2),
        TM_POOL_BIT(2, 10, 0, "Down B", poolCat2),
        TM_POOL_BIT(2, 11, 0, "Neutral B", poolCat2),
        TM_POOL_BIT(2, 12, 1, "U-Smash", poolCat2),
        TM_POOL_BIT(2, 13, 1, "SH Nair", poolCat2),
        TM_POOL_BIT(2, 14, 1, "SH Fair", poolCat2),
        TM_POOL_BIT(2, 15, 0, "SH Bair", poolCat2),
        TM_POOL_BIT(2, 16, 0, "SH Uair", poolCat2),
        TM_POOL_BIT(2, 17, 0, "SH Dair", poolCat2),
        TM_POOL_BIT(2, 41, 0, "SHFFL Nair", poolCat2),
        TM_POOL_BIT(2, 42, 0, "SHFFL Fair", poolCat2),
        TM_POOL_BIT(2, 43, 0, "SHFFL Bair", poolCat2),
        TM_POOL_BIT(2, 44, 0, "SHFFL Uair", poolCat2),
        TM_POOL_BIT(2, 45, 0, "SHFFL Dair", poolCat2),
        TM_POOL_BIT(2, 31, 0, "DJC Nair", poolCat2Djc),
        TM_POOL_BIT(2, 32, 0, "DJC Fair", poolCat2Djc),
        TM_POOL_BIT(2, 33, 0, "DJC Bair", poolCat2Djc),
        TM_POOL_BIT(2, 34, 0, "DJC Uair", poolCat2Djc),
        TM_POOL_BIT(2, 35, 0, "DJC Dair", poolCat2Djc),
        TM_POOL_BIT(2, 36, 0, "Float Nair", poolCat2Float),
        TM_POOL_BIT(2, 37, 0, "Float Fair", poolCat2Float),
        TM_POOL_BIT(2, 38, 0, "Float Bair", poolCat2Float),
        TM_POOL_BIT(2, 39, 0, "Float Uair", poolCat2Float),
        TM_POOL_BIT(2, 40, 0, "Float Dair", poolCat2Float),
        TM_POOL_BIT(2, 18, 1, "Wavedash Away", poolCat2),
        TM_POOL_BIT(2, 26, 0, "Wavedash Toward", poolCat2),
        TM_POOL_BIT(2, 27, 0, "Wavedash Down", poolCat2),
        TM_POOL_BIT(2, 19, 0, "Slot 1", poolCat2),
        TM_POOL_BIT(2, 20, 0, "Slot 2", poolCat2),
        TM_POOL_BIT(2, 21, 0, "Slot 3", poolCat2),
        TM_POOL_BIT(2, 22, 0, "Slot 4", poolCat2),
        TM_POOL_BIT(2, 23, 0, "Slot 5", poolCat2),
        TM_POOL_BIT(2, 24, 0, "Slot 6", poolCat2),
        TM_POOL_BIT(2, 47, 0, "Slot 7", poolCat2),
        TM_POOL_BIT(2, 48, 0, "Slot 8", poolCat2),
        TM_POOL_BIT(2, 49, 0, "Slot 9", poolCat2),
        TM_POOL_BIT(2, 50, 0, "Slot 10", poolCat2),
        TM_POOL_BIT(2, 51, 0, "Slot 11", poolCat2),
        TM_POOL_BIT(2, 52, 0, "Slot 12", poolCat2)
    };
#undef TM_POOL_BIT
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kCounterRows) + TM_COUNT(kPoolRows)
                         == kCpuAllRowCount,
                     cpu_all_row_count);

    extern const Page kCounterPool = TM_PAGE("Custom Mix", kPoolRows);
#else
#define TM_PAGE_GEN_CPU_OPTIONS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_CPU_OPTIONS

    void detachCpuPages()
    {
        kTdiLabels = NULL;
        kCounterGround = NULL;
        kCounterAir = NULL;
        kCounterShield = NULL;
    }
#endif
}
}
}

#undef NA
