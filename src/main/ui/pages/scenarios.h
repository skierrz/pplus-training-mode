#pragma once

#include <string.h>
#include <types.h>

#include "main/ui/menu.h"

// Session-only Scenario Preset menu values, stored in ui::menuScratch() past
// kPoolCatScratchOffset / kDiDisplayScratchOffset so they are never
// persisted to the SD card and never auto-warp fighters on boot.
namespace tm {
namespace ui {
namespace pages {
    enum {
        kScenarioScratchOffset = kScenarioScratchOffsetBase,
        kPresetOff = 0,
        kPresetComboLab = 1,
        kPresetTechchase = 2,
        kPresetEdgeguard = 3,
        kPresetShieldPressure = 4,
        kPresetShieldDrop = 5,
        kPresetLedgetech = 6,
        kPresetSlideOff = 7,
        kPresetGrabDefense = 8,
        kPresetMultiHitSdi = 9,
        kPresetCrouchCancel = 10
    };

    struct ScenarioMenuState {
        u8 preset;            // extra::ScenarioId (0 = Off, 1..10 = presets)
        u8 autoReset;         // 0 = Off, 1 = On
        u8 side;              // 0 = Right, 1 = Left, 2 = Random, 3 = Alternate
        u8 multiHitMove;      // 0 = Auto (Best), 1..8 explicit moves
        u8 oosAction;         // 0 = Grab .. 6 = Random, 7 = Custom Pool
        u8 ledgetechSpawn;    // 0 = Close Low, 1 = Deep Low, 2 = Far Out, 3 = High, 4 = Random
        u8 ledgetechDj;       // 0 = Available, 1 = Spent
        u8 ledgetechAttack;   // 0 = Dtilt, 1 = Ftilt, 2 = Fsmash, 3 = Down Smash [def], 4 = Dair, 5 = Neutral B, 6 = Side B, 7 = Random
        u8 shieldDropPlat;    // 0 = Left, 1 = Right, 2 = Top, 3 = Random
        u8 shieldDropSpacing; // 0 = Random, 1 = Close, 2 = Under, 3 = Far
        u8 shieldDropFacing;  // 0 = Toward, 1 = Away, 2 = Random
        u8 grabAction;        // 0 = Hold (Mash Out), 1 = Random Throw, 2..5 = F/B/U/D Throw, 6 = Stand (P1 Grabs)
        u8 grabPctMode;       // 0 = Random 0-79%, 1 = Current P1 %
        // Techchase
        u8 techSetup;         // 0 = Tumble Drop [def], 1 = Free Hit
        u8 techPosition;      // 0 = Ground [def], 1..4 = Platform 1..4, 5 = Custom
        u8 techEscape;        // 0 = Intang Flash [def], 1 = Spotdodge, 2 = Jab, 3 = Jump, 4 = Shield, 5 = Roll, 6 = None
        u8 techInvisMode;     // 0 = Off, 1 = CPU, 2 = All, 3 = Flash
        u8 techInvisDelay;    // 0..15f
        u8 techSound;         // 0/1
        u8 techPreDrift;      // 0..5 (main::PreTechDrift)
        u8 techTdi;           // 0 = Random, 1 = None, 2 = Away, 3 = Toward, 4 = Survival
        u8 techShowReaction;  // 0/1
        // Edgeguard
        u8 edgeguardSetup;    // 0 = Knockback Launch [def], 1 = Offstage Spawn
        u8 edgeguardStrength; // 0 = Weak, 1 = Normal [def], 2 = Strong, 3 = Random
        u8 edgeguardDist;     // 0 = Mid [def], 1 = Deep, 2 = High, 3 = Random
        u8 edgeguardDj;       // 0 = Available [def], 1 = Spent, 2 = Random
        u8 edgeguardMixup;    // 0 = Mixed [def], 1 = Low, 2 = High, 3 = Direct
        // Ledgetech
        u8 ledgetechStart;    // 0 = Revival Platform [def], 1 = Instant Drop
        u8 ledgetechTiming;   // 0 = Hold Active [def], 1 = Timed Swing
        // Shield Pressure / OoS Role
        u8 shieldRole;        // 0 = Offense [def], 1 = Defense
        u8 shieldDefAttack;   // 0 = Aerial [def], 1 = Tilt, 2 = Smash, 3 = Dash Attack, 4 = Getup Attack, 5 = Random
        // Active Shield Drop & Under-Platform Slide-Off
        u8 shieldDropAttack;  // 0 = SH Aerial [def], 1 = Tilt, 2 = Down Smash, 3 = Off
        u8 slideOffAttack;    // 0 = Under Up Air [def], 1 = Under Fair, 2 = Under Nair, 3 = On-Plat Ftilt, 4 = Random
        u8 slideOffStart;     // 0 = Knockdown [def], 1 = Tumble, 2 = Standing
        u8 edgeguardReset;    // 0 = Stage Safe [def], 1 = Ledge Grab
        u8 variance;          // 0 = Off [def], 1 = Low, 2 = Med, 3 = High

        ScenarioMenuState& operator=(const ScenarioMenuState& o)
        {
            memcpy(this, &o, sizeof(*this));
            return *this;
        }
    };

    TM_STATIC_ASSERT(static_cast<u32>(kScenarioScratchOffset) > static_cast<u32>(kDiDisplayScratchOffset),
                     tm_scenario_scratch_after_flags);
    TM_STATIC_ASSERT(kScenarioScratchOffset + sizeof(ScenarioMenuState) <= kScratchBytes,
                     tm_scenario_scratch_fits_menu_scratch);

    inline ScenarioMenuState* scenarioMenuState()
    {
        return reinterpret_cast<ScenarioMenuState*>(menuScratch() + kScenarioScratchOffset);
    }

    // Session-only Tech Practice Lab Menu values, stored past ScenarioMenuState
    // in ui::menuScratch() and synced live with extra's drillHud + drillPractice.
    enum {
        kPracticeScratchOffset = kPracticeScratchOffsetBase
    };

    struct PracticeMenuState {
        u8 activeDrill;      // 0 = none, 1..8 = drills::DrillId
        u8 mode;             // BTT mode mirror (0 = Timed 30s, 1 = Timed 60s, 2 = Infinite)
        u8 psAttackMode;     // 0 = Projectile, 1 = Physical
        u8 psHeight;         // 0 = Low, 1 = Mid, 2 = High, 3 = Ground, 4 = Random
        u8 psCadence;        // 0 = Slow, 1 = Medium, 2 = Fast, 3 = Random
        u8 ledgeResetSide;   // 0 = Same, 1 = Opposite, 2 = Random
        u8 ledgeAutoReset;   // 0 = Off, 1 = On
        u8 ledgeInvulnLimit; // 0 = P+ 5-Grab, 1 = Unlimited
        u8 lcancelTarget;    // 0 = Off, 1 = Stationary CPU, 2 = Shielding CPU, 3 = Moving CPU
        u8 floatDjcTarget;   // 0 = Off, 1 = Stationary CPU, 2 = Shielding CPU, 3 = Moving CPU
        u8 wdTargetZone;     // 0 = Off, 1 = On
    };

    TM_STATIC_ASSERT(kPracticeScratchOffset >= kScenarioScratchOffset + sizeof(ScenarioMenuState),
                     tm_practice_scratch_after_scenarios);
    TM_STATIC_ASSERT(kPracticeScratchOffset + sizeof(PracticeMenuState) <= kRecAfterPlayScratchOffset,
                     tm_practice_scratch_before_rec_after);
    TM_STATIC_ASSERT(kPracticeScratchOffset + sizeof(PracticeMenuState) <= kScratchBytes,
                     tm_practice_scratch_fits_menu_scratch);

    inline PracticeMenuState* practiceMenuState()
    {
        return reinterpret_cast<PracticeMenuState*>(menuScratch() + kPracticeScratchOffset);
    }

    // Extended session-only Scenario controls (Leniency, canonical presets,
    // sub-modes, and goals) stored after kPsMoveScratchOffset in menuScratch().
    enum ScenarioLeniency {
        kLeniencyForgiving = 0,
        kLeniencyNormal = 1,
        kLeniencyStrict = 2,
        kLeniencyCount = 3
    };

    enum {
        kScenarioExtScratchOffset = kScenarioExtScratchOffsetBase
    };

    struct ScenarioExtMenuState {
        u8 leniency;        // 0 = Forgiving, 1 = Normal [def], 2 = Strict
        u8 sdiPreset;       // 0 = Fox U-Throw->U-Air, 1 = Lucas U-Smash, 2 = Squirtle, 3 = Sonic, 4 = Fox Drill->Shine, 5 = Custom
        u8 sdiLucasSetup;   // 0 = Direct / Techchase, 1 = D-Air -> U-Smash
        u8 ledgetechMode;   // 0 = Below-Ledge Edgeguard, 1 = Offstage Spike -> Walltech
        u8 ledgetechPreset; // per-mode canonical preset index (0 = default)
        u8 slideOffPreset;  // 0 = Marth, 1 = Roy, 2 = Fox, 3 = Custom
        u8 ccPreset;             // 0 = Standing CC, 1 = Run-Up CC, 2 = CC vs Grab, 3 = Cutoff Read
        u8 ccMove;               // 0 = Pokes .. 7 = SHFFL Aerial
        u8 ccPercent;            // 0 = 0%, 1 = 15%, 2 = 30%, 3 = 50%, 4 = Current %
        u8 grabDiGoal;           // 0 = Auto, 1 = Survival, 2 = Away, 3 = In
        u8 grabMixup;            // 0 = Instant, 1 = Pummel Mixup, 2 = Hold Mixup
        u8 randomPercent;        // 0 = Off, 1 = +-6%, 2 = +-14%, 3 = +-25%
        u8 shieldDefRandomDelay; // 0 = Off (fixed 10f beat), 1 = On (8..36f random)
        u8 edgeguardRole;        // 0 = Offense (edgeguard CPU), 1 = Defense (recover vs CPU)
        u8 edgeguardCpuGuard;    // 0 = Mix, 1 = Hold Ledge, 2 = Smash Ledge, 3 = Offstage Aerial, 4 = Stage Control
        u8 ccRandomDelay;        // 0 = Off (steady beat), 1 = Varied (10..38f random)

        ScenarioExtMenuState& operator=(const ScenarioExtMenuState& o)
        {
            memcpy(this, &o, sizeof(*this));
            return *this;
        }
    };

    TM_STATIC_ASSERT(static_cast<u32>(kScenarioExtScratchOffset) > static_cast<u32>(kPsMoveScratchOffset),
                     tm_scenario_ext_after_ps_move);
    TM_STATIC_ASSERT(kScenarioExtScratchOffset + sizeof(ScenarioExtMenuState) <= kOlimarScratchOffset,
                     tm_scenario_ext_before_olimar);
    TM_STATIC_ASSERT(kScenarioExtScratchOffset + sizeof(ScenarioExtMenuState) <= kScratchBytes,
                     tm_scenario_ext_fits_menu_scratch);

    inline ScenarioExtMenuState* scenarioExtMenuState()
    {
        return reinterpret_cast<ScenarioExtMenuState*>(menuScratch() + kScenarioExtScratchOffset);
    }

    // Session-only Item Training curated pause menu options (4 B at kItemScratchOffset).
    struct ItemMenuState {
        u8 focus;      // 0=Free Item Lab, 1=AGT, 2=Grounded Glide Toss, 3=Plat Z-Drop, 4=Z-Juggling
        u8 itemChoice; // 0=Auto (Fighter), 1..8 Stage-0 verified items
        u8 refillMode; // 0=On Empty, 1=Manual (D-Right)
        u8 dummyMode;  // 0=Off, 1=Stand, 2=Shield, 3=Juggle CPU
    };

    TM_STATIC_ASSERT(kItemScratchOffset + sizeof(ItemMenuState) <= kScratchBytes,
                     tm_item_scratch_fits_menu_scratch);

    inline ItemMenuState* itemMenuState()
    {
        return reinterpret_cast<ItemMenuState*>(menuScratch() + kItemScratchOffset);
    }

    // Session-only Techchase Role & Defense knobs (4 B at kTechchaseDefScratchOffset).
    struct TechchaseDefMenuState {
        u8 role;          // 0 = Offense [def], 1 = Defense
        u8 chaserStyle;   // 0 = Reaction Grab [def], 1 = Delayed Regrab, 2 = Punish Attack, 3 = Mixup
        u8 reactionDelay; // 14..22 frames (default 16)
        u8 pad;
    };

    TM_STATIC_ASSERT(sizeof(TechchaseDefMenuState) == 4, tm_tcd_menu_state_4b);
    TM_STATIC_ASSERT(kTechchaseDefScratchOffset + sizeof(TechchaseDefMenuState) <= kScratchBytes,
                     tm_tcd_scratch_fits_menu_scratch);

    inline TechchaseDefMenuState* techchaseDefMenuState()
    {
        return reinterpret_cast<TechchaseDefMenuState*>(menuScratch() + kTechchaseDefScratchOffset);
    }

    // Session-only Shield Drop custom mix, SDI filtered routine / matchup preset,
    // Slide-Off timing cue, and Combo Lab escape delay state (8 B at kScenarioAuxScratchOffset).
    struct ScenarioAuxMenuState {
        u8 shieldDropMixMask;      // 6-bit mask: Below U-Air/SHFFL/U-Tilt/U-Smash + On Plat D-Air/F-Tilt (def 0x3F)
        u8 sdiRoutine;             // 0..N index into loaded CPU's verified P+ 3.2.1b SDI routines
        u8 sdiMatchupPreset;       // 0..9 curated matchup preset index (0xFF = custom / current CPU)
        u8 slideTimingCue;         // 0 = Off, 1 = On (default 1)
        u8 comboEscapeDelay;       // 0..15 actionable frames after hitstun before Combo Lab escape (default 0)
        u8 comboEscapeRandomDelay; // 0 = Off, 1 = +-1f, 2 = +-2f, 3 = +-3f, 4 = +-5f (default 0)
        u8 pad[2];

        ScenarioAuxMenuState& operator=(const ScenarioAuxMenuState& o)
        {
            memcpy(this, &o, sizeof(*this));
            return *this;
        }
    };

    TM_STATIC_ASSERT(sizeof(ScenarioAuxMenuState) == 8, tm_scen_aux_menu_state_8b);
    TM_STATIC_ASSERT(kScenarioAuxScratchOffset + sizeof(ScenarioAuxMenuState) <= kScratchBytes,
                     tm_scen_aux_scratch_fits_menu_scratch);

    inline ScenarioAuxMenuState* scenarioAuxMenuState()
    {
        return reinterpret_cast<ScenarioAuxMenuState*>(menuScratch() + kScenarioAuxScratchOffset);
    }
}
}
}
