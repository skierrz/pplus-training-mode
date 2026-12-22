#include "main/ui/pages/scenarios.h"

#include <stddef.h>

#include "main/cpu/actions.h"
#include "main/extra.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#include "shared/drill_session.h"

// Unified P+ Lab Scenario Presets and Combo Trainer entry.
// Preset values live in ui::menuScratch() at kScenarioScratchOffset (session-only).
namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    TM_LABELS_EXTERN_DECL(kTechInvisLabels, 4);
    TM_LABELS_EXTERN_DECL(kPreTechDriftLabels, 6);
#endif

#pragma dont_inline on
    static u8 activePreset()
    {
        return main::extraLoaded() ? scenarioMenuState()->preset : kPresetOff;
    }

    static bool presetIs(u8 id)
    {
        return activePreset() == id;
    }

    static bool presetFieldEq(u8 id, u16 off, u8 val, bool eq)
    {
        if (activePreset() != id)
        {
            return false;
        }
        u8 cur = reinterpret_cast<const u8*>(scenarioMenuState())[off];
        return eq ? (cur == val) : (cur != val);
    }
#pragma dont_inline reset

#pragma dont_inline on
    static bool presetRowVisible()
    {
        return main::extraLoaded() && practiceMenuState()->activeDrill == 0;
    }

    static bool editPoolActive(u8 presetId, u8 cat, bool fieldCond)
    {
        bool on = presetIs(presetId) && fieldCond;
        if (on)
        {
            primePoolCategory(cat);
        }
        else
        {
            clearPoolCategoryPrime(cat);
        }
        return on;
    }
#pragma dont_inline reset

    static bool scenarioActive()
    {
        return activePreset() != kPresetOff;
    }

    static bool scenarioSideActive()
    {
        u8 p = activePreset();
        return p != kPresetOff && p != kPresetShieldDrop;
    }

    static bool scenarioComboLabActive() { return presetIs(kPresetComboLab); }
    static void comboEscapeChanged()
    {
        main::Settings& s = main::settings();
        cpu::CpuOptions& c = s.cpu.options;
        switch (s.comboTrainer.postHitstunEscape)
        {
        case main::kComboEscapeDodge:
            c.counterGround = cpu::kGroundSpotdodge;
            c.counterAir = cpu::kAirAirdodge;
            break;
        case main::kComboEscapeJumpInvuln:
            c.counterGround = cpu::kGroundShortHop;
            c.counterAir = cpu::kAirJumpAway;
            break;
        case main::kComboEscapeCounter:
            if ((c.counterGround | c.counterAir | c.counterShield) == 0)
            {
                c.counterGround = cpu::kGroundSpotdodge;
                c.counterAir = cpu::kAirJumpNeutral;
                c.counterShield = cpu::kShieldGrab;
            }
            break;
        case main::kComboEscapeCustomPool:
            c.counterGround = cpu::kGroundCustomPool;
            c.counterAir = cpu::kAirCustomPool;
            c.counterShield = cpu::kShieldCustomPool;
            break;
        case main::kComboEscapeNone:
            c.counterGround = c.counterAir = c.counterShield = 0;
            break;
        default:
            break;
        }
    }
    static bool scenarioEditAirPoolActive()
    {
        return editPoolActive(kPresetComboLab, cpu::kListAir,
                              main::settings().comboTrainer.postHitstunEscape == main::kComboEscapeCustomPool);
    }
    static bool scenarioTechchaseActive() { return presetIs(kPresetTechchase); }
    static bool scenarioTechInvisDelayActive()
    {
        return presetFieldEq(kPresetTechchase, offsetof(ScenarioMenuState, techInvisMode), main::kTechInvisCpu, true);
    }
    static bool scenarioEdgeguardActive() { return presetIs(kPresetEdgeguard); }
    static bool scenarioEdgeguardLaunchActive()
    {
        return presetFieldEq(kPresetEdgeguard, offsetof(ScenarioMenuState, edgeguardSetup), 0, true);
    }
    static bool scenarioEdgeguardSpawnActive()
    {
        return presetFieldEq(kPresetEdgeguard, offsetof(ScenarioMenuState, edgeguardSetup), 1, true);
    }
    static bool scenarioShieldPressureActive() { return presetIs(kPresetShieldPressure); }
    static bool scenarioShieldOffenseActive()
    {
        return presetFieldEq(kPresetShieldPressure, offsetof(ScenarioMenuState, shieldRole), 0, true);
    }
    static bool scenarioEditShieldPoolActive()
    {
        return editPoolActive(kPresetShieldPressure, cpu::kListShield,
                              scenarioMenuState()->shieldRole == 0 && scenarioMenuState()->oosAction == 10);
    }
    static bool scenarioShieldDefenseActive()
    {
        return presetFieldEq(kPresetShieldPressure, offsetof(ScenarioMenuState, shieldRole), 1, true);
    }
    static bool scenarioShieldDropActive() { return presetIs(kPresetShieldDrop); }
    static bool scenarioSdSpacingActive()
    {
        return presetFieldEq(kPresetShieldDrop, offsetof(ScenarioMenuState, shieldDropAttack), 4, false);
    }
    static bool scenarioSdFacingActive()
    {
        return scenarioSdSpacingActive() && scenarioMenuState()->shieldDropAttack != 7;
    }
    static bool scenarioLedgetechActive() { return presetIs(kPresetLedgetech); }
    static bool scenarioSlideOffActive() { return presetIs(kPresetSlideOff); }
    static bool scenarioGrabActive() { return presetIs(kPresetGrabDefense); }
    static bool scenarioGrabDmgActive()
    {
        return presetFieldEq(kPresetGrabDefense, offsetof(ScenarioMenuState, grabAction), 6, false);
    }
    static bool scenarioMultiHitActive() { return presetIs(kPresetMultiHitSdi); }

    static void practiceChanged() { main::extraScenarioCall(main::kScenarioPracticeChanged); }

    static bool practiceActive() { return main::extraLoaded() && practiceMenuState()->activeDrill != 0; }

#pragma dont_inline on
    static bool practiceDrillIs(u8 id) { return main::extraLoaded() && practiceMenuState()->activeDrill == id; }
#pragma dont_inline reset

    static bool practiceLedgeActive() { return practiceDrillIs(1); }
    static bool practiceWdActive() { return practiceDrillIs(2); }
    static bool practiceLcActive() { return practiceDrillIs(3); }
    static bool practiceFloatActive() { return practiceDrillIs(4); }
    static bool practicePsActive() { return practiceDrillIs(5); }
    static bool practicePsProjActive() { return practiceDrillIs(5) && practiceMenuState()->psAttackMode == 0; }
    static void stopPracticeDrill() { main::extraScenarioCall(main::kScenarioStopDrill); }
    static void resetScenarioSettings() { main::extraScenarioCall(main::kScenarioResetScenarioSettings); }
    static void resetDrillSettings() { main::extraScenarioCall(main::kScenarioResetDrillSettings); }
    static void scenarioTechSoundChanged()
    {
        if (scenarioMenuState()->techSound != 0)
        {
            ui::auditionAudioCue();
        }
        main::extraScenarioChanged();
    }

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kPresets)
        TM_L("Off") TM_L("Combo Lab") TM_L("Techchase") TM_L("Edgeguard") TM_L("Shield Pressure")
        TM_L("Shield Drop") TM_L("Ledgetech") TM_L("Slide-Off") TM_L("Grab Defense")
        TM_L("SDI Training") TM_L("Crouch Cancel")
    TM_LABELS_END
    TM_LABELS_BEGIN(kSides) TM_L("Right") TM_L("Left") TM_L("Random") TM_L("Alternate") TM_LABELS_END
    TM_LABELS_BEGIN(kVariances) TM_L("Off") TM_L("Low") TM_L("Medium") TM_L("High") TM_LABELS_END
    TM_LABELS_BEGIN(kTechSetups) TM_L("Tumble Drop") TM_L("Free Hit") TM_LABELS_END
    TM_LABELS_BEGIN(kTechPositions)
        TM_L("Ground") TM_L("Platform 1") TM_L("Platform 2") TM_L("Platform 3") TM_L("Platform 4") TM_L("Custom")
    TM_LABELS_END
    TM_LABELS_BEGIN(kTechEscapes) TM_L("Flash on Miss") TM_L("Spotdodge") TM_L("Jab") TM_L("Jump") TM_L("Shield") TM_L("Roll") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kTechTdis) TM_L("Random") TM_L("None") TM_L("Away") TM_L("Toward") TM_L("Survival") TM_LABELS_END
    TM_LABELS_BEGIN(kEdgeSetups) TM_L("Knockback Launch") TM_L("Offstage Spawn") TM_LABELS_END
    TM_LABELS_BEGIN(kEdgeStrengths) TM_L("Weak") TM_L("Normal") TM_L("Strong") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kEdgeDists) TM_L("Mid") TM_L("Deep") TM_L("High") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kEdgeDjs) TM_L("Available") TM_L("Spent") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kEdgeMixups) TM_L("Mixed") TM_L("Low (Sweetspot)") TM_L("High") TM_L("Direct") TM_LABELS_END
    TM_LABELS_BEGIN(kEdgeResets) TM_L("Stage Safe") TM_L("Ledge Grab") TM_LABELS_END
    TM_LABELS_BEGIN(kShieldRoles) TM_L("Offense") TM_L("Defense") TM_LABELS_END
    TM_LABELS_BEGIN(kOosActions)
        TM_L("Grab") TM_L("Up B") TM_L("Up Smash") TM_L("Down B") TM_L("Spotdodge") TM_L("Roll Away")
        TM_L("SH Nair") TM_L("SH Bair") TM_L("Wavedash Away") TM_L("Random") TM_L("Custom Mix")
    TM_LABELS_END
    TM_LABELS_BEGIN(kShieldDefAttacks)
        TM_L("SHFFL Nair") TM_L("SHFFL Dair") TM_L("SHFFL Bair") TM_L("Dash Attack") TM_L("Getup Attack") TM_L("Random")
    TM_LABELS_END
    TM_LABELS_BEGIN(kLtStarts) TM_L("Revival Platform") TM_L("Instant Drop") TM_LABELS_END
    TM_LABELS_BEGIN(kLtTimings) TM_L("Always Active") TM_L("Timed") TM_LABELS_END
    TM_LABELS_BEGIN(kLedgetechSpawns)
        TM_L("Close Low") TM_L("Deep Low") TM_L("Far Out") TM_L("High") TM_L("Random")
    TM_LABELS_END
    TM_LABELS_BEGIN(kLedgetechAttacks)
        TM_L("F-Smash") TM_L("D-Smash") TM_L("D-Tilt") TM_L("F-Tilt")
        TM_L("Offstage D-Air") TM_L("Ledge-Drop B-Air") TM_L("Random")
    TM_LABELS_END
    TM_LABELS_BEGIN(kShieldDropPlats) TM_L("Left") TM_L("Right") TM_L("Top") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kShieldDropAttacks)
        TM_L("Full Hop U-Air") TM_L("SHFFL Aerial") TM_L("Up-Tilt") TM_L("Up-Smash")
        TM_L("On Plat Pressure") TM_L("Random Mix") TM_L("Custom Mix") TM_L("Off")
    TM_LABELS_END
    TM_LABELS_BEGIN(kShieldDropSpacing) TM_L("Close") TM_L("Under") TM_L("Far") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kShieldDropFacing) TM_L("Toward") TM_L("Away") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kSlideOffStarts) TM_L("Standing") TM_L("Knockdown") TM_L("Tumble") TM_LABELS_END
    TM_LABELS_BEGIN(kSlideOffAttacks)
        TM_L("Under Uair") TM_L("Under Fair") TM_L("Under Nair") TM_L("On-Plat F-Tilt") TM_L("Random")
    TM_LABELS_END
    TM_LABELS_BEGIN(kGrabActions)
        TM_L("Hold (Mash Out)") TM_L("Random Throw") TM_L("F-Throw") TM_L("B-Throw") TM_L("U-Throw") TM_L("D-Throw") TM_L("Stand (P1 Grabs)")
    TM_LABELS_END
    TM_LABELS_BEGIN(kGrabPctModes) TM_L("Random 0-79%") TM_L("Low 20%") TM_L("Mid 65%") TM_L("Kill 110%") TM_LABELS_END
    TM_LABELS_BEGIN(kMultiHitMoves)
        TM_L("Auto (Best)") TM_L("Nair") TM_L("Fair") TM_L("Uair") TM_L("Dair") TM_L("Rapid Jab") TM_L("Up B") TM_L("Side B") TM_L("Down B")
    TM_LABELS_END
    TM_LABELS_BEGIN(kPsAtkModes) TM_L("Projectile") TM_L("Physical") TM_LABELS_END
    TM_LABELS_BEGIN(kPsHeights) TM_L("Low") TM_L("Mid") TM_L("High") TM_L("Ground") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kPsCadences) TM_L("Slow") TM_L("Medium") TM_L("Fast") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kLedgeSides) TM_L("Same Side") TM_L("Opposite") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kLedgeInvulns) TM_L("P+ 5-Grab Limit") TM_L("Unlimited") TM_LABELS_END
    TM_LABELS_BEGIN(kPracticeTargets) TM_L("Off") TM_L("Stationary CPU") TM_L("Shielding CPU") TM_L("Moving CPU") TM_LABELS_END
    TM_LABELS_BEGIN(kComboPostEscapes) TM_L("Dodge") TM_L("Jump Out") TM_L("Counter") TM_L("Custom Mix") TM_L("None") TM_LABELS_END
    TM_LABELS_BEGIN(kComboResetDelays) TM_L("Instant") TM_L("15f") TM_L("30f") TM_L("45f") TM_L("60f") TM_LABELS_END
    TM_LABELS_BEGIN(kComboResetTargets) TM_L("Both Fighters") TM_L("CPU Only") TM_L("Load State") TM_LABELS_END
    TM_LABELS_BEGIN(kComboTechLabels) TM_L("Random") TM_L("In Place") TM_L("Away") TM_L("Toward") TM_L("Miss") TM_LABELS_END

#define TM_SCEN_OFF(f) static_cast<u16>(kScenarioScratchOffset + offsetof(ScenarioMenuState, f))
#define TM_SCEN_CHOICE(name, field, labels, count, def, en)                                               \
    TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled,                             \
                    TM_SCEN_OFF(field), count, def, name, labels, main::extraScenarioChanged, en)
#define TM_PRAC_OFF(f) static_cast<u16>(kPracticeScratchOffset + offsetof(PracticeMenuState, f))
#define TM_PRAC_CHOICE(name, field, labels, count, def, en)                                               \
    TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled,                             \
                    TM_PRAC_OFF(field), count, def, name, labels, practiceChanged, en)
#define TM_PRAC_TOGGLE(name, field, def, en)                                                \
    TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, \
           TM_PRAC_OFF(field), 0, 1, def, name, NULL, practiceChanged, en)

    static const Option kRows[] = {
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, TM_SCEN_OFF(preset), 11, 0,
                        "Preset", kPresets, main::extraScenarioChanged, presetRowVisible),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, TM_SCEN_OFF(autoReset),
               0, 1, 1, "Auto-Reset", NULL, main::extraScenarioChanged, scenarioActive),
        TM_SCEN_CHOICE("Side", side, kSides, 4, 0, scenarioSideActive),
        TM_SCEN_CHOICE("Random Spacing", variance, kVariances, 4, 0, scenarioActive),
        // Combo Lab inline quick-knobs
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(comboTrainer.postHitstunEscape),
                        main::kComboEscapeCount, main::kComboEscapeDodge, "Combo Escape", kComboPostEscapes,
                        comboEscapeChanged, scenarioComboLabActive),
        TM_ROW(::tm::ui::kKindMenu, ::tm::ui::kFlagHideWhenDisabled, 0, 0, P_COUNTER_POOL, 0, "Edit Escape Mix", NULL,
               NULL, scenarioEditAirPoolActive),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(comboTrainer.resetDelay), main::kComboDelayCount,
                        main::kComboDelay30, "Reset Delay", kComboResetDelays, NULL, scenarioComboLabActive),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.tdi), cpu::kTdiCount, 0,
                        "DI", kTdiLabels, NULL, scenarioComboLabActive),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(cpu.options.tech), 5, 0,
                        "Tech Option", kComboTechLabels, NULL, scenarioComboLabActive),
        TM_ROW_CHOICE_P(::tm::ui::kFlagHideWhenDisabled, TM_FIELD(comboTrainer.resetTarget),
                        main::kComboResetTargetCount, main::kComboResetBoth, "Combo Reset", kComboResetTargets, NULL,
                        scenarioComboLabActive),
        // Techchase inline rows
        TM_SCEN_CHOICE("Setup", techSetup, kTechSetups, 2, 0, scenarioTechchaseActive),
        TM_SCEN_CHOICE("Position", techPosition, kTechPositions, 6, 0, scenarioTechchaseActive),
        TM_SCEN_CHOICE("Escape", techEscape, kTechEscapes, 7, 0, scenarioTechchaseActive),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled,
               TM_SCEN_OFF(techShowReaction), 0, 1, 0, "Reaction Timer", NULL, main::extraScenarioChanged,
               scenarioTechchaseActive),
        TM_SCEN_CHOICE("Tech Invisibility", techInvisMode, kTechInvisLabels, 4, 0, scenarioTechchaseActive),
        TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled,
               TM_SCEN_OFF(techInvisDelay), 0, 15, 0, "Invisibility Delay", "%df", main::extraScenarioChanged,
               scenarioTechInvisDelayActive),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled,
               TM_SCEN_OFF(techSound), 0, 1, 0, "Tech Sound Cue", NULL, scenarioTechSoundChanged,
               scenarioTechchaseActive),
        TM_SCEN_CHOICE("Tumble Drift", techPreDrift, kPreTechDriftLabels, 6, 0, scenarioTechchaseActive),
        TM_SCEN_CHOICE("DI", techTdi, kTechTdis, 5, 0, scenarioTechchaseActive),
        // Edgeguard inline rows
        TM_SCEN_CHOICE("Setup", edgeguardSetup, kEdgeSetups, 2, 0, scenarioEdgeguardActive),
        TM_SCEN_CHOICE("Launch Strength", edgeguardStrength, kEdgeStrengths, 4, 1, scenarioEdgeguardLaunchActive),
        TM_SCEN_CHOICE("Distance", edgeguardDist, kEdgeDists, 4, 0, scenarioEdgeguardSpawnActive),
        TM_SCEN_CHOICE("CPU Double Jump", edgeguardDj, kEdgeDjs, 3, 0, scenarioEdgeguardSpawnActive),
        TM_SCEN_CHOICE("Recovery Mixup", edgeguardMixup, kEdgeMixups, 4, 0, scenarioEdgeguardActive),
        TM_SCEN_CHOICE("Reset On", edgeguardReset, kEdgeResets, 2, 0, scenarioEdgeguardActive),
        // Shield Pressure rows
        TM_SCEN_CHOICE("Role", shieldRole, kShieldRoles, 2, 0, scenarioShieldPressureActive),
        TM_SCEN_CHOICE("CPU OoS", oosAction, kOosActions, 11, 0, scenarioShieldOffenseActive),
        TM_ROW(::tm::ui::kKindMenu, ::tm::ui::kFlagHideWhenDisabled, 0, 0, P_COUNTER_POOL, 0, "Edit OoS Mix", NULL,
               NULL, scenarioEditShieldPoolActive),
        TM_SCEN_CHOICE("CPU Attack", shieldDefAttack, kShieldDefAttacks, 6, 0, scenarioShieldDefenseActive),
        // Ledgetech rows
        TM_SCEN_CHOICE("Start", ledgetechStart, kLtStarts, 2, 0, scenarioLedgetechActive),
        TM_SCEN_CHOICE("CPU Swing", ledgetechTiming, kLtTimings, 2, 0, scenarioLedgetechActive),
        TM_SCEN_CHOICE("Spawn Position", ledgetechSpawn, kLedgetechSpawns, 5, 0, scenarioLedgetechActive),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled,
                        TM_SCEN_OFF(ledgetechDj), 2, 0, "P1 Double Jump", kEdgeDjs, main::extraScenarioChanged,
                        scenarioLedgetechActive),
        TM_SCEN_CHOICE("CPU Attack", ledgetechAttack, kLedgetechAttacks, 7, 0, scenarioLedgetechActive),
        // Shield Drop rows
        TM_SCEN_CHOICE("Platform", shieldDropPlat, kShieldDropPlats, 4, 0, scenarioShieldDropActive),
        TM_SCEN_CHOICE("CPU Attack", shieldDropAttack, kShieldDropAttacks, 8, 0, scenarioShieldDropActive),
        TM_SCEN_CHOICE("CPU Spacing", shieldDropSpacing, kShieldDropSpacing, 4, 0, scenarioSdSpacingActive),
        TM_SCEN_CHOICE("CPU Facing", shieldDropFacing, kShieldDropFacing, 3, 0, scenarioSdFacingActive),
        // Slide-Off rows
        TM_SCEN_CHOICE("P1 Start", slideOffStart, kSlideOffStarts, 3, 0, scenarioSlideOffActive),
        TM_SCEN_CHOICE("CPU Attack", slideOffAttack, kSlideOffAttacks, 5, 0, scenarioSlideOffActive),
        // Grab Defense rows
        TM_SCEN_CHOICE("CPU Action", grabAction, kGrabActions, 7, 0, scenarioGrabActive),
        TM_SCEN_CHOICE("P1 Damage", grabPctMode, kGrabPctModes, 4, 0, scenarioGrabDmgActive),
        // Multi-Hit SDI rows
        TM_SCEN_CHOICE("Multi-Hit Move", multiHitMove, kMultiHitMoves, 9, 0, scenarioMultiHitActive),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Reset Rep", NULL,
               main::extraScenarioResetNow, scenarioActive),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Reset Scenario Settings", NULL,
               resetScenarioSettings, scenarioActive),
        // Active Tech Practice drill options (hidden unless a Tech Practice drill is running)
        TM_PRAC_CHOICE("Attack Mode", psAttackMode, kPsAtkModes, 2, 0, practicePsActive),
        TM_PRAC_CHOICE("Shot Height", psHeight, kPsHeights, 5, 0, practicePsProjActive),
        TM_PRAC_CHOICE("Cadence", psCadence, kPsCadences, 4, 1, practicePsActive),
        TM_PRAC_CHOICE("Ledge Side", ledgeResetSide, kLedgeSides, 3, 0, practiceLedgeActive),
        TM_PRAC_TOGGLE("Ledge Auto-Reset", ledgeAutoReset, 1, practiceLedgeActive),
        TM_PRAC_CHOICE("Ledgegrab Limit", ledgeInvulnLimit, kLedgeInvulns, 2, 0, practiceLedgeActive),
        TM_PRAC_CHOICE("Practice Dummy", lcancelTarget, kPracticeTargets, 4, 0, practiceLcActive),
        TM_PRAC_CHOICE("Practice Dummy", floatDjcTarget, kPracticeTargets, 4, 0, practiceFloatActive),
        TM_PRAC_TOGGLE("Target Zone", wdTargetZone, 0, practiceWdActive),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(comboTrainer.randomizePosition), 0, 1,
               0, "Randomize Position", NULL, NULL, scenarioComboLabActive),
        TM_ROW(::tm::ui::kKindToggle, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(comboTrainer.randomizeDamage), 0, 1, 0,
               "Randomize Damage", NULL, NULL, scenarioComboLabActive),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Reset Drill Settings",
               NULL, resetDrillSettings, practiceActive),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Exit Drill",
               NULL, stopPracticeDrill, practiceActive)
    };
#undef TM_PRAC_TOGGLE
#undef TM_PRAC_CHOICE
#undef TM_PRAC_OFF
#undef TM_SCEN_CHOICE
#undef TM_SCEN_OFF
    TM_STATIC_ASSERT(TM_COUNT(kRows) == kScenariosRowCount, scenarios_row_count);

    extern const Page kScenarios = TM_PAGE("Scenarios", kRows);
#else
#define TM_PAGE_GEN_SCENARIOS
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_SCENARIOS
#endif
}
}
}
