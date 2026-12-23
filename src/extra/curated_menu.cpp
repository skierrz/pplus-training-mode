#include "extra/curated_menu.h"

#include <cstdio>
#include <stddef.h>
#include <string.h>

#include "extra/curated_isolation_core.h"
#include "extra/drill_practice_core.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "extra/scenario_presets_core.h"
#include "main/display/display.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/overlays.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/lab_menu.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/pages/scenarios.h"
#include "shared/drill_session.h"

#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_SCEN)
#define TM_CM_HAS_SCEN 1
#else
#define TM_CM_HAS_SCEN 0
#endif
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_DRILLS)
#define TM_CM_HAS_DRILLS 1
#else
#define TM_CM_HAS_DRILLS 0
#endif
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_CHAR)
#define TM_CM_HAS_CHAR 1
#else
#define TM_CM_HAS_CHAR 0
#endif

namespace tm {
namespace extra {
    namespace {
        enum {
            kCurCatCount = 4,
            kCurUtilCount = 3,
            kCurMaxMain = 18,
            kCurMaxVis = 14,
            kCurMaxPref = 16,
            kCurMaxSub = 20,
            kCurMaxAux = 10,
            kBttModeScratchTimed60 = 1,  // 0 = Timed 30s, 1 = Timed 60s, 2 = Infinite
            kBttModeScratchInfinite = 2,
            kSynthPage = 0xFEu
        };

        enum CuratedVisualsKind {
            kCurVisNoDi = 0,      // Solo drills, Dynamic drills, Powershield, Shield Drop, Shield Pressure, Footstool
            kCurVisFocused = 1,   // 2P + DI Display (Techchase, Edgeguard, SDI, Ledgetech, Slide-Off, CC, Grab)
            kCurVisSandbox = 2    // Combo Lab (2P + Combo Counter + DI Display)
        };

        enum CuratedMenuFlag {
            kCmSoloDefault = 1 << 0,
            kCmDynamicSolo = 1 << 1,
            kCmDirectGlobalOsd = 1 << 2,
            kCmShowSuggested = 1 << 3,
            kCmShowOsdPresets = 1 << 4,
            kCmBlockSavestates = 1 << 5,
            kCmGateSpeedByMode = 1 << 6,
            kCmBlockDpadDownAlways = 1 << 7,
            kCmKeepDpadUp = 1 << 9,
            kCmKeepDpadDown = 1 << 10,
            kCmKeepSavestateDp = 1 << 11,
            kCmHasSub = 1 << 12,
            kCmSanitizeCpuInit = 1 << 13,
            kCmAllowLedgeHud = 1 << 14,
            kCmIsScenario = 1 << 15
        };

        enum CuratedSynthRow {
            kSynthBttMode = 0,
            kSynthBttCam = 1,
            kSynthRestart = 2,
            kSynthPsMove = 3,
            kSynthSubMenu = 4,
            kSynthLinkCpu = 5,
            kSynthLinkStageCast = 6,
            kSynthResetMode = 7,
            kSynthLeniency = 8,
            kSynthSdiPreset = 9,
            kSynthSdiLucasSetup = 10,
            kSynthLtMode = 11,
            kSynthLtBelowPreset = 12,
            kSynthLtSpikePreset = 13,
            kSynthSwapCpu = 14,
            kSynthSlidePreset = 15,
            kSynthCcPreset = 16,
            kSynthCcMove = 17,
            kSynthCcPercent = 18,
            kSynthGrabDiGoal = 19,
            kSynthGrabMixup = 20,
            kSynthCcRandomDelay = 21,
            kSynthItemFocus = 22,
            kSynthItemChoice = 23,
            kSynthItemRefill = 24,
            kSynthItemDummy = 25,
            kSynthTcMoveCpu = 26,
            kSynthTcMoveHmn = 27,
            kSynthRandomPercent = 28,
            kSynthShieldDefDelay = 29,
            kSynthEgRole = 30,
            kSynthEgCpuGuard = 31,
            kSynthEgP1Dj = 32,
            kSynthTcRole = 33,
            kSynthTcDefStyle = 34,
            kSynthTcDefReact = 35,
            kSynthItemFuse = 36,
            kSynthWdShGrace = 37,
            kSynthSdEditMix = 38,
            kSynthSdiRoutine = 39,
            kSynthSdiMatchup = 40,
            kSynthSlideTimingCue = 41,
            kSynthLedgeStart = 42,
            kSynthLinkOlimar = 43,
            kSynthComboEscDelay = 44,
            kSynthComboEscRandDelay = 45
        };

        struct RowRef {
            u8 page;
            u8 row;
        };

        // 40-byte zero-relocation mode descriptor (0 pointers -> 0 R_PPC_ADDR32 relocs).
        struct CuratedModeDesc {
            u32 allowedOsdMask;
            u32 allowedOsdMaskSolo;
            u32 isolationAllowBase;
            u32 isolationAllowFree;
            u32 hiddenPagesLo;
            u16 flags;
            u16 mainStart;
            u16 subStart;
            u8 modeId;
            u8 visualsKind;
            u8 mainCount;
            u8 subCount;
            u8 tab0StrIdx;
            u8 titleStrIdx;
            u8 subTitleStrIdx;
            u8 resetLblStrIdx;
            u8 zActionStrIdx;
            u8 mainDescIdx;
            u8 resetDescIdx;
            u8 swapWarnDescIdx;
            u8 restartLblStrIdx;
            u8 pad;
        };

        TM_STATIC_ASSERT(sizeof(CuratedModeDesc) == 40, tm_curated_mode_desc_40b);

#ifndef TM_MODULE_EXTRA
        // Single packed NUL-separated string table for tab/page/action labels (0 pointer relocs).
        static const char kCurStrings[] =
            "\0"                         // 0: empty
            "Targets\0"                  // 1
            "Break the Targets\0"        // 2
            "Reset BTT Settings\0"       // 3
            "Restart Run\0"              // 4
            "Restart Run\0"              // 5
            "Ledgedash\0"                // 6
            "Reset Drill Settings\0"     // 7
            "Reset Rep\0"                // 8
            "Restart Drill\0"            // 9
            "Wavedash\0"                 // 10
            "Wavedash\0"                 // 11
            "Restart Drill\0"            // 12
            "L-Cancel\0"                 // 13
            "Float & DJC\0"              // 14
            "Float & DJC\0"              // 15
            "Powershield\0"              // 16
            "Combo\0"                    // 17
            "Combo Lab\0"                // 18
            "CPU & Lab Setup\0"          // 19
            "Reset Combo Settings\0"     // 20
            "Techchase\0"                // 21
            "Tech Options\0"             // 22
            "Reset Tech Settings\0"      // 23
            "Edgeguard\0"                // 24
            "Speed & Stage\0"            // 25
            "Reset Mode Settings\0"      // 26
            "Visuals\0"                  // 27
            "OSDs\0"                     // 28
            "Preferences\0"              // 29
            "Credits\0"                  // 30
            "Return to Mode Select\0"    // 31
            "Reset Rep\0"                // 32
            "CPU Options\0"              // 33
            "Stage & Cast\0"             // 34
            "SDI\0"                      // 35
            "SDI Training\0"             // 36
            "Reset SDI Settings\0"       // 37
            "Ledgetech\0"                // 38
            "Ledgetech\0"                // 39
            "Slide-Off\0"                // 40
            "Crouch Cancel\0"            // 41
            "Crouch Cancel\0"            // 42
            "Shield Drop\0"              // 43
            "Shield Pressure\0"          // 44
            "Shield Pressure\0"          // 45
            "Grab Defense\0"             // 46
            "Grab Defense\0"             // 47
            "Reset Mode Settings\0"      // 48
            "Preferences\0"              // 49
            "Footstool\0"                // 50
            "Reset Ledge Settings\0"     // 51
            "Reset Slide Settings\0"     // 52
            "Reset CC Settings\0"        // 53
            "Reset Drop Settings\0"      // 54
            "Reset Shield Settings\0"    // 55
            "Reset Grab Settings\0"      // 56
            "Item Training\0"            // 57
            "Restart Drill\0"            // 58
            "Reset Item Settings\0"      // 59
            "Setup\0"                    // 60
            "Character\0"                // 61
            "Edit Attack Mix\0"          // 62
            "Below U-Air\0"              // 63
            "Below SHFFL\0"              // 64
            "Below U-Tilt\0"             // 65
            "Below U-Smash\0"            // 66
            "On Plat D-Air\0"            // 67
            "On Plat F-Tilt\0"           // 68
            "CPU Attack\0"               // 69
            "Matchup Presets\0"          // 70
            "Timing Cue\0"               // 71
            "Active\0"                   // 72
            "Olimar";                    // 73
#endif

        const char* curDesc(int idx)
        {
            return optionDesc(static_cast<u8>(ui::pages::P_COUNT + 1), static_cast<u8>(idx));
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        const char* nulStrAt(const char* p, int idx)
        {
            while (idx > 0)
            {
                while (*p++ != '\0') {}
                idx--;
            }
            return p;
        }

        const char* curStr(int idx)
        {
#ifdef TM_MODULE_EXTRA
            return extraString(kExtraStrCurStrings, static_cast<u8>(idx));
#else
            return nulStrAt(kCurStrings, idx);
#endif
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        // Canonical page hide masks (defense-in-depth; P_COUNT <= 32 fits in 32-bit Lo).
        static const u32 kHideLoSolo =
            (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS) | (1u << ui::pages::P_CPU)
            | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY) | (1u << ui::pages::P_STAGE_CAST)
            | (1u << ui::pages::P_CONTROLS) | (1u << ui::pages::P_CPU_OVERLAYS) | (1u << ui::pages::P_CPU_INFO)
            | (1u << ui::pages::P_OLIMAR) | (1u << ui::pages::P_RESET_DATA) | (1u << ui::pages::P_SAVESTATES)
            | (1u << ui::pages::P_LAB_ITEMS);

        static const u32 kHideLo2p =
            (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS) | (1u << ui::pages::P_CPU)
            | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY) | (1u << ui::pages::P_STAGE_CAST)
            | (1u << ui::pages::P_CONTROLS) | (1u << ui::pages::P_OLIMAR) | (1u << ui::pages::P_RESET_DATA)
            | (1u << ui::pages::P_SAVESTATES) | (1u << ui::pages::P_LAB_ITEMS);

        static const u32 kHideLoCombo =
            (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS)
            | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY)
            | (1u << ui::pages::P_CONTROLS) | (1u << ui::pages::P_RESET_DATA) | (1u << ui::pages::P_SAVESTATES)
            | (1u << ui::pages::P_LAB_ITEMS);

        // Flat zero-relocation row pool for all Curated Tab-0 & Subpage menus.
        static const RowRef kRowPool[] = {
            // [0..6] Speed & Stage with platforms (6 rows base; +Olimar > at [6] for BTT)
            {ui::pages::P_STAGE_CAST, 1},  // Hazards
            {ui::pages::P_STAGE_CAST, 2},  // Platforms
            {ui::pages::P_STAGE_CAST, 3},  // Left Platform
            {ui::pages::P_STAGE_CAST, 4},  // Right Platform
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 4},     // Frame Advance
            {kSynthPage, kSynthLinkOlimar}, // Olimar > (hidden unless Olimar is in the match)

            // [7..10] Speed & Stage grounded/ledge (3 rows base; +Olimar > at [10] for Footstool & Shield Pressure)
            {ui::pages::P_STAGE_CAST, 1},  // Hazards
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 4},     // Frame Advance
            {kSynthPage, kSynthLinkOlimar}, // Olimar > (hidden unless Olimar is in the match)

            // [11..15] BTT Main (5 rows)
            {kSynthPage, kSynthBttMode},
            {kSynthPage, kSynthBttCam},
            {kSynthPage, kSynthRestart},
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {kSynthPage, kSynthSubMenu},   // Speed & Stage >

            // [16..19] L-Cancel Main (4 rows)
            {ui::pages::P_SCENARIOS, 51},  // Practice Dummy
            {kSynthPage, kSynthRestart},   // Restart Drill
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {kSynthPage, kSynthSubMenu},   // Speed & Stage >

            // [20..23] Float & DJC Main (4 rows)
            {ui::pages::P_SCENARIOS, 52},  // Practice Dummy (default Off)
            {kSynthPage, kSynthRestart},   // Restart Drill
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap > (P1 6-cast filter)
            {kSynthPage, kSynthSubMenu},   // Speed & Stage >

            // [24..30] Powershield Main (7 rows)
            {ui::pages::P_SCENARIOS, 45},  // Attack Mode
            {ui::pages::P_SCENARIOS, 46},  // Shot Height
            {ui::pages::P_SCENARIOS, 47},  // Cadence
            {kSynthPage, kSynthPsMove},    // CPU Movement (Still / Pace)
            {kSynthPage, kSynthRestart},   // Restart Drill
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {kSynthPage, kSynthSubMenu},   // Speed & Stage >

            // [31..38] Combo Lab Subpage "CPU & Lab Setup" (8 rows)
            {ui::pages::P_SCENARIOS, 2},       // Side
            {kSynthPage, kSynthRandomPercent}, // Random %
            {kSynthPage, kSynthLinkCpu},       // CPU Options > (P_CPU)
            {kSynthPage, kSynthLinkStageCast}, // Stage & Cast > (P_STAGE_CAST)
            {ui::pages::P_GENERAL, 7},         // Camera
            {ui::pages::P_GENERAL, 6},         // Move Staling
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 4},         // Frame Advance

            // [39..50] Techchase Main (12 rows; 7-10 visible depending on Role)
            {kSynthPage, kSynthTcRole},     // Role (Offense / Defense)
            {ui::pages::P_SCENARIOS, 10},   // Setup (Offense)
            {ui::pages::P_SCENARIOS, 11},   // Position (Offense)
            {ui::pages::P_SCENARIOS, 12},   // Escape (Offense)
            {ui::pages::P_SCENARIOS, 18},   // DI (Offense)
            {kSynthPage, kSynthTcDefStyle}, // CPU Style (Defense)
            {kSynthPage, kSynthTcDefReact}, // CPU Reaction (Defense)
            {ui::pages::P_SCENARIOS, 1},    // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},    // Random Spacing (Offense)
            {kSynthPage, kSynthSubMenu},    // Tech Options / Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},   // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},   // Fighter Swap >

            // [51..67] Techchase Subpage "Tech Options" / "Speed & Stage" (17 rows)
            {ui::pages::P_SCENARIOS, 2},       // Side
            {kSynthPage, kSynthTcMoveCpu},     // Move CPU
            {kSynthPage, kSynthTcMoveHmn},     // Move Player
            {kSynthPage, kSynthRandomPercent}, // Random %
            {ui::pages::P_SCENARIOS, 13},      // Reaction Timer
            {ui::pages::P_SCENARIOS, 14},      // Tech Invisibility
            {ui::pages::P_SCENARIOS, 15},      // Invisibility Delay (hidden unless Hide CPU)
            {ui::pages::P_SCENARIOS, 16},      // Tech Sound Cue
            {ui::pages::P_SCENARIOS, 17},      // Tumble Drift
            {ui::pages::P_TECH, 7},            // Mixup Weights > (P_TECH_WEIGHTS)
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 4},         // Frame Advance
            {ui::pages::P_STAGE_CAST, 1},      // Hazards
            {ui::pages::P_STAGE_CAST, 2},      // Platforms
            {ui::pages::P_STAGE_CAST, 3},      // Left Platform
            {ui::pages::P_STAGE_CAST, 4},      // Right Platform
            {kSynthPage, kSynthLinkOlimar},    // Olimar > (hidden unless Olimar is in the match)

            // [68..84] Edgeguard Main (17 rows; 11-13 visible depending on Role, Setup, & Custom DI)
            {kSynthPage, kSynthEgRole},     // Role (Offense / Defense)
            {ui::pages::P_SCENARIOS, 19},   // Setup
            {ui::pages::P_SCENARIOS, 20},   // Launch Strength (Launch only)
            {ui::pages::P_SCENARIOS, 21},   // Distance (Spawn only)
            {ui::pages::P_SCENARIOS, 22},   // CPU Double Jump (Offense + Spawn only)
            {kSynthPage, kSynthEgP1Dj},     // P1 Double Jump (Defense + Spawn only)
            {ui::pages::P_SCENARIOS, 23},   // Recovery Mixup (Offense only)
            {ui::pages::P_CPU, 4},          // DI (Offense only)
            {ui::pages::P_CPU, 5},          // Pick DI Angle (Offense + DI == Custom only)
            {kSynthPage, kSynthEgCpuGuard}, // CPU Edgeguard (Defense only)
            {ui::pages::P_SCENARIOS, 24},   // Reset On
            {ui::pages::P_SCENARIOS, 2},    // Side
            {ui::pages::P_SCENARIOS, 1},    // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},    // Random Spacing
            {kSynthPage, kSynthSubMenu},    // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},   // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},   // Fighter Swap >

            // [85..95] Edgeguard Subpage "Speed & Stage" (11 rows; Offense/Defense role-scoped)
            {ui::pages::P_CPU, 0},             // CPU Damage (Offense only)
            {ui::pages::P_GENERAL, 0},         // P1 Damage (Defense only)
            {kSynthPage, kSynthRandomPercent}, // Random %
            {ui::pages::P_CPU, 16},            // Ledge Option (Offense + Stage Safe only)
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 4},         // Frame Advance
            {ui::pages::P_STAGE_CAST, 1},      // Hazards
            {ui::pages::P_STAGE_CAST, 2},      // Platforms
            {ui::pages::P_STAGE_CAST, 3},      // Left Platform
            {ui::pages::P_STAGE_CAST, 4},      // Right Platform
            {kSynthPage, kSynthLinkOlimar},    // Olimar > (hidden unless Olimar is in the match)

            // [94..98] SDI Training Subpage "Speed & Stage" (5 rows)
            {kSynthPage, kSynthRandomPercent}, // Random %
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 4},         // Frame Advance
            {ui::pages::P_STAGE_CAST, 1},      // Hazards
            {ui::pages::P_STAGE_CAST, 0},      // Fighter Swap >

            // [99..105] Ledgetech Subpage "Speed & Stage" (7 rows; ledge mode)
            {ui::pages::P_SCENARIOS, 29},      // Start
            {ui::pages::P_SCENARIOS, 32},      // P1 Double Jump
            {ui::pages::P_SCENARIOS, 2},       // Side
            {kSynthPage, kSynthRandomPercent}, // Random %
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 4},         // Frame Advance
            {ui::pages::P_STAGE_CAST, 1},      // Hazards

            // [106..114] Slide-Off Subpage "Speed & Stage" (9 rows)
            {ui::pages::P_SCENARIOS, 38},      // P1 Start
            {kSynthPage, kSynthRandomPercent}, // Random %
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 4},         // Frame Advance
            {ui::pages::P_STAGE_CAST, 1},      // Hazards
            {ui::pages::P_STAGE_CAST, 2},      // Platforms
            {ui::pages::P_STAGE_CAST, 3},      // Left Platform
            {ui::pages::P_STAGE_CAST, 4},      // Right Platform
            {kSynthPage, kSynthLinkOlimar},    // Olimar > (hidden unless Olimar is in the match)

            // [115..123] Crouch Cancel Main (9 rows; 8-9 visible)
            {kSynthPage, kSynthCcPreset},   // Situation
            {kSynthPage, kSynthCcMove},     // CPU Attacks
            {kSynthPage, kSynthCcPercent},  // P1 Damage (hidden in Cutoff Read)
            {ui::pages::P_SCENARIOS, 2},    // Side
            {ui::pages::P_SCENARIOS, 1},    // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},    // Random Spacing
            {kSynthPage, kSynthSubMenu},    // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},   // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},   // Fighter Swap >

            // [124..129] Crouch Cancel Subpage "Speed & Stage" (6 rows)
            {kSynthPage, kSynthRandomPercent},  // Random %
            {kSynthPage, kSynthCcRandomDelay},  // Random Delay (Off / Varied)
            {ui::pages::P_GENERAL, 5},          // Game Speed
            {ui::pages::P_GENERAL, 4},          // Frame Advance
            {ui::pages::P_STAGE_CAST, 1},       // Hazards
            {kSynthPage, kSynthLinkOlimar},     // Olimar > (hidden unless Olimar is in the match)

            // [130..140] Shield Pressure Main (11 rows; 8-9 visible)
            {ui::pages::P_SCENARIOS, 25},       // Role
            {ui::pages::P_SCENARIOS, 26},       // CPU OoS (Offense)
            {ui::pages::P_SCENARIOS, 27},       // Edit OoS Mix (Offense + Custom Mix)
            {ui::pages::P_SCENARIOS, 28},       // CPU Attack (Defense)
            {kSynthPage, kSynthShieldDefDelay}, // Random Delay (Defense)
            {ui::pages::P_SCENARIOS, 2},        // Side
            {ui::pages::P_SCENARIOS, 1},        // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},        // Random Spacing
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},       // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},       // Fighter Swap >

            // [141..150] Grab Defense Main (10 rows; 8-10 visible)
            {ui::pages::P_SCENARIOS, 40},      // CPU Action
            {kSynthPage, kSynthGrabDiGoal},    // DI Goal (Throw modes)
            {kSynthPage, kSynthGrabMixup},     // Throw Mixup (Throw modes)
            {ui::pages::P_SCENARIOS, 41},      // P1 Damage
            {ui::pages::P_SCENARIOS, 2},       // Side
            {ui::pages::P_SCENARIOS, 1},       // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},       // Random Spacing
            {kSynthPage, kSynthSubMenu},       // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},      // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},      // Fighter Swap >

            // [151..154] Grab Defense Subpage "Speed & Stage" (4 rows)
            {kSynthPage, kSynthRandomPercent}, // Random %
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 4},         // Frame Advance
            {ui::pages::P_STAGE_CAST, 1},      // Hazards

            // [155..158] Footstool Main (4 rows)
            {ui::pages::P_CPU, 3},         // CPU Behavior (Stand / Shield / Crouch / Jump)
            {kSynthPage, kSynthRestart},   // Restart Drill
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {kSynthPage, kSynthSubMenu},   // Speed & Stage >

            // [159..166] Item Training Main (8 rows)
            {kSynthPage, kSynthItemFocus},      // Focus
            {kSynthPage, kSynthItemChoice},     // Item
            {kSynthPage, kSynthItemFuse},       // Item Fuse
            {kSynthPage, kSynthItemRefill},     // Auto-Refill
            {kSynthPage, kSynthItemDummy},      // Practice Dummy
            {kSynthPage, kSynthRestart},        // Restart Drill
            {ui::pages::P_STAGE_CAST, 0},       // Fighter Swap >
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >

            // [167..171] Wavedash Main (5 rows)
            {ui::pages::P_SCENARIOS, 53},       // Target Zone
            {kSynthPage, kSynthWdShGrace},      // Short-Hop 1f Grace
            {kSynthPage, kSynthRestart},        // Restart Drill
            {ui::pages::P_STAGE_CAST, 0},       // Fighter Swap >
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >

            // [172..181] Shield Drop Main (10 rows; 9-10 visible)
            {ui::pages::P_SCENARIOS, 34},       // Platform
            {ui::pages::P_SCENARIOS, 35},       // CPU Attack
            {kSynthPage, kSynthSdEditMix},      // Edit Attack Mix > (Custom Mix only)
            {ui::pages::P_SCENARIOS, 36},       // CPU Spacing
            {ui::pages::P_SCENARIOS, 37},       // CPU Facing
            {ui::pages::P_SCENARIOS, 1},        // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},        // Random Spacing
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},       // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},       // Fighter Swap >

            // [182..190] Ledgetech Main (9 rows; 8-9 visible, loaded-CPU-driven across all 45 fighters)
            {ui::pages::P_SCENARIOS, 33},       // CPU Attack
            {ui::pages::P_SCENARIOS, 30},       // CPU Swing
            {ui::pages::P_SCENARIOS, 31},       // Spawn Position
            {kSynthPage, kSynthLeniency},       // Difficulty (Timed or Offstage D-Air)
            {ui::pages::P_SCENARIOS, 1},        // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},        // Random Spacing
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},       // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},       // Fighter Swap >

            // [191..199] SDI Training Main (9 rows; CPU Attack + Matchup Presets + Tab-0 P1 Damage)
            {kSynthPage, kSynthSdiRoutine},     // CPU Attack
            {kSynthPage, kSynthSdiMatchup},     // Matchup Presets >
            {ui::pages::P_GENERAL, 0},          // P1 Damage
            {kSynthPage, kSynthLeniency},       // Difficulty
            {ui::pages::P_SCENARIOS, 2},        // Side
            {ui::pages::P_SCENARIOS, 1},        // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},        // Random Spacing
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},       // Reset Rep

            // [200..209] Slide-Off Main (10 rows; 9 visible in Preset, 10 in Custom; Timing Cue default On)
            {kSynthPage, kSynthSlidePreset},    // Preset
            {ui::pages::P_SCENARIOS, 39},       // CPU Attack (Custom only)
            {kSynthPage, kSynthSwapCpu},        // Load Preset CPU
            {ui::pages::P_SCENARIOS, 2},        // Side
            {kSynthPage, kSynthSlideTimingCue}, // Timing Cue (On / Off, default On)
            {ui::pages::P_SCENARIOS, 1},        // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},        // Random Spacing
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >
            {ui::pages::P_SCENARIOS, 43},       // Reset Rep
            {ui::pages::P_STAGE_CAST, 0},       // Fighter Swap >

            // [210..216] Ledgedash Main (7 rows)
            {kSynthPage, kSynthLedgeStart},     // Start (Drop to Ledge / On Ledge)
            {ui::pages::P_SCENARIOS, 48},       // Ledge Side
            {ui::pages::P_SCENARIOS, 49},       // Ledge Auto-Reset
            {ui::pages::P_SCENARIOS, 50},       // Ledgegrab Limit
            {kSynthPage, kSynthRestart},        // Restart Drill
            {ui::pages::P_STAGE_CAST, 0},       // Fighter Swap >
            {kSynthPage, kSynthSubMenu},        // Speed & Stage >

            // [217..232] Combo Lab Main (16 rows; Escape Delay / Random Delay hidden when Escape == None; Olimar > hidden unless in match)
            {ui::pages::P_CPU, 0},              // CPU Damage
            {ui::pages::P_SCENARIOS, 4},        // Combo Escape
            {ui::pages::P_SCENARIOS, 5},        // Edit Escape Mix (hidden unless Custom Mix)
            {kSynthPage, kSynthComboEscDelay},     // Escape Delay (0f..15f, hidden when None)
            {kSynthPage, kSynthComboEscRandDelay}, // Random Delay (Off / +-1f..+-5f, hidden when None)
            {ui::pages::P_SCENARIOS, 6},        // Reset Delay
            {ui::pages::P_SCENARIOS, 7},        // DI
            {ui::pages::P_CPU, 5},              // Pick DI Angle (hidden unless DI == Custom)
            {ui::pages::P_SCENARIOS, 8},        // Tech Option
            {ui::pages::P_SCENARIOS, 9},        // Combo Reset
            {ui::pages::P_SCENARIOS, 1},        // Auto-Reset
            {ui::pages::P_SCENARIOS, 3},        // Random Spacing
            {kSynthPage, kSynthLinkOlimar},     // Olimar > (hidden unless Olimar is in the match)
            {kSynthPage, kSynthSubMenu},        // CPU & Lab Setup >
            {ui::pages::P_SCENARIOS, 43},       // Reset Rep
            {ui::pages::P_STAGE_CAST, 0}        // Fighter Swap >
        };
        TM_STATIC_ASSERT(sizeof(kRowPool) / sizeof(kRowPool[0]) == 235, tm_curated_row_pool_count);

        // Track-1 clean Visuals templates (6-8 default visible rows -> 0 default scroll;
        // Overlays & Cues and Debug & Collision scope cleanly to P1 in Solo modes).
        static const RowRef kVisNoDiSrc[10] = {
            {ui::pages::P_DISPLAY, 0},      // Hitboxes
            {ui::pages::P_DISPLAY, 1},      // Hitbox Colors (conditional)
            {ui::pages::P_DISPLAY, 3},      // Overlays & Cues > (P1-scoped in Solo)
            {ui::pages::P_DISPLAY, 5},      // Input Viewer
            {ui::pages::P_DISPLAY, 6},      // Remapped Buttons (conditional)
            {ui::pages::P_DISPLAY, 7},      // Button Labels (conditional)
            {ui::pages::P_DISPLAY, 8},      // Frame Meter
            {ui::pages::P_DISPLAY, 9},      // Move Frame Data (conditional)
            {ui::pages::P_DISPLAY, 10},     // Match HUD
            {ui::pages::P_DISPLAY, 12}      // Debug & Collision > (single quiet Track-2 door)
        };

        static const RowRef kVisFocusedSrc[11] = {
            {ui::pages::P_DISPLAY, 0},      // Hitboxes
            {ui::pages::P_DISPLAY, 1},      // Hitbox Colors (conditional)
            {ui::pages::P_DISPLAY, 2},      // DI Display
            {ui::pages::P_DISPLAY, 3},      // Overlays & Cues >
            {ui::pages::P_DISPLAY, 5},      // Input Viewer
            {ui::pages::P_DISPLAY, 6},      // Remapped Buttons (conditional)
            {ui::pages::P_DISPLAY, 7},      // Button Labels (conditional)
            {ui::pages::P_DISPLAY, 8},      // Frame Meter
            {ui::pages::P_DISPLAY, 9},      // Move Frame Data (conditional)
            {ui::pages::P_DISPLAY, 10},     // Match HUD
            {ui::pages::P_DISPLAY, 12}      // Debug & Collision >
        };

        static const RowRef kVisSandboxSrc[12] = {
            {ui::pages::P_DISPLAY, 0},      // Hitboxes
            {ui::pages::P_DISPLAY, 1},      // Hitbox Colors (conditional)
            {ui::pages::P_DISPLAY, 2},      // DI Display
            {ui::pages::P_DISPLAY, 3},      // Overlays & Cues >
            {ui::pages::P_DISPLAY, 4},      // Combo Counter
            {ui::pages::P_DISPLAY, 5},      // Input Viewer
            {ui::pages::P_DISPLAY, 6},      // Remapped Buttons (conditional)
            {ui::pages::P_DISPLAY, 7},      // Button Labels (conditional)
            {ui::pages::P_DISPLAY, 8},      // Frame Meter
            {ui::pages::P_DISPLAY, 9},      // Move Frame Data (conditional)
            {ui::pages::P_DISPLAY, 10},     // Match HUD
            {ui::pages::P_DISPLAY, 12}      // Debug & Collision >
        };

        static const u32 kDrillAllowBase = kCuratedAllowStageOptions | kCuratedResetLayer2;

        static const CuratedModeDesc kModeDescs[kCurModeCount] = {
            // 0: None (unused sentinel)
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},

            // 1: Break the Targets! (uses its own drillOsds slot 16 -> never mutates Home Lab OSDs)
            {kOsdMaskBtt, kOsdMaskBtt, kDrillAllowBase | kCuratedAllowOlimar, kCuratedAllowGameSpeed,
             kHideLoSolo & ~(1u << ui::pages::P_OLIMAR),
             kCmSoloDefault | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownAlways | kCmKeepDpadUp | kCmHasSub,
             11, 0,
             kCurModeBtt, kCurVisNoDi, 5, 7,
             60, 2, 25, 3, 4, 0, 4, 8, 5, 0},

            // 2: Ledgedash
            {kOsdMaskLedgedash, kOsdMaskLedgedash, kDrillAllowBase | kCuratedAllowGameSpeed, 0u,
             kHideLoSolo,
             kCmSoloDefault | kCmShowSuggested | kCmBlockSavestates
                 | kCmKeepDpadUp | kCmKeepDpadDown | kCmHasSub | kCmAllowLedgeHud,
             212, 7,
             kCurModeLedgedash, kCurVisNoDi, 7, 3,
             60, 6, 25, 7, 9, 14, 22, 24, 9, 0},

            // 3: Wavedash
            {kOsdMaskWavedash, kOsdMaskWavedash, kDrillAllowBase | kCuratedAllowGameSpeed, 0u,
             kHideLoSolo,
             kCmSoloDefault | kCmShowSuggested | kCmBlockSavestates
                 | kCmKeepDpadUp | kCmKeepDpadDown | kCmHasSub,
             169, 0,
             kCurModeWavedash, kCurVisNoDi, 5, 6,
             60, 11, 25, 7, 9, 15, 22, 24, 9, 0},

            // 4: L-Cancel
            {kOsdMaskLCancel2p, kOsdMaskLCancelSolo, kDrillAllowBase | kCuratedAllowGameSpeed, 0u,
             kHideLo2p,
             kCmDynamicSolo | kCmShowSuggested | kCmBlockSavestates
                 | kCmKeepDpadUp | kCmKeepDpadDown | kCmHasSub,
             16, 0,
             kCurModeLCancel, kCurVisNoDi, 4, 6,
             60, 13, 25, 7, 9, 16, 22, 24, 9, 0},

            // 5: Float & DJC
            {kOsdMaskLCancel2p, kOsdMaskLCancelSolo, kDrillAllowBase | kCuratedAllowGameSpeed, 0u,
             kHideLo2p,
             kCmDynamicSolo | kCmShowSuggested | kCmBlockSavestates
                 | kCmKeepDpadUp | kCmKeepDpadDown | kCmHasSub,
             20, 0,
             kCurModeFloatDjc, kCurVisNoDi, 4, 6,
             60, 15, 25, 7, 9, 17, 22, 24, 9, 0},

            // 6: Powershield
            {kOsdMaskPowershield, kOsdMaskPowershield, kDrillAllowBase | kCuratedAllowGameSpeed, 0u,
             kHideLo2p,
             kCmShowSuggested | kCmBlockSavestates
                 | kCmKeepDpadUp | kCmKeepDpadDown | kCmHasSub,
             24, 7,
             kCurModePowershield, kCurVisNoDi, 7, 3,
             60, 16, 25, 7, 9, 18, 22, 24, 9, 0},

            // 7: Combo Lab
            {kCurOsdMaskAll, kCurOsdMaskAll,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions
                 | kCuratedAllowComboTrainer | kCuratedAllowCameraMode
                 | kCuratedAllowOlimar | kCuratedResetLayer2,
             0u, kHideLoCombo,
             kCmShowOsdPresets | kCmKeepDpadUp | kCmKeepDpadDown | kCmKeepSavestateDp
                 | kCmHasSub | kCmSanitizeCpuInit | kCmAllowLedgeHud | kCmIsScenario,
             219, 31,
             kCurModeComboLab, kCurVisSandbox, 16, 8,
             60, 18, 19, 20, 8, 19, 23, 24, 32, 0},

            // 8: Techchase (D-Pad Up/Down hard-bound to step Position -> omit kCmKeepDpadUp/Down)
            {kOsdMaskTechchase, kOsdMaskTechchase,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions
                 | kCuratedAllowOlimar | kCuratedResetLayer2,
             0u, kHideLo2p & ~(1u << ui::pages::P_OLIMAR),
             kCmShowSuggested | kCmBlockSavestates | kCmBlockDpadDownAlways
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             39, 51,
             kCurModeTechchase, kCurVisFocused, 12, 17,
             60, 21, 22, 23, 8, 20, 23, 24, 32, 0},

            // 9: Edgeguard
            {kOsdMaskEdgeguard, kOsdMaskEdgeguard,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions
                 | kCuratedAllowComboTrainer | kCuratedAllowOlimar | kCuratedResetLayer2,
             0u, kHideLo2p & ~(1u << ui::pages::P_OLIMAR),
             kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmAllowLedgeHud | kCmIsScenario,
             68, 85,
             kCurModeEdgeguard, kCurVisFocused, 17, 11,
             60, 24, 25, 26, 8, 21, 23, 24, 32, 0},

            // 10: SDI Training
            {kOsdMaskSdi, kOsdMaskSdi,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             193, 96,
             kCurModeSdi, kCurVisFocused, 9, 5,
             60, 36, 25, 37, 8, 30, 23, 24, 32, 0},

            // 11: Ledgetech
            {kOsdMaskLedgetech, kOsdMaskLedgetech,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             184, 101,
             kCurModeLedgetech, kCurVisFocused, 9, 7,
             60, 39, 25, 51, 8, 31, 23, 24, 32, 0},

            // 12: Slide-Off
            {kOsdMaskSlideOff, kOsdMaskSlideOff,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowOlimar | kCuratedResetLayer2,
             0u, kHideLo2p & ~(1u << ui::pages::P_OLIMAR),
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             202, 108,
             kCurModeSlideOff, kCurVisFocused, 10, 9,
             60, 40, 25, 52, 8, 39, 23, 24, 32, 0},

            // 13: Crouch Cancel
            {kOsdMaskCc, kOsdMaskCc,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowOlimar | kCuratedResetLayer2,
             0u, kHideLo2p & ~(1u << ui::pages::P_OLIMAR),
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             117, 126,
             kCurModeCc, kCurVisFocused, 9, 6,
             60, 42, 25, 53, 8, 40, 23, 24, 32, 0},

            // 14: Shield Drop (D-Pad Up hard-bound to cycle platform -> drop kCmKeepDpadUp)
            {kOsdMaskShieldDrop, kOsdMaskShieldDrop,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             174, 0,
             kCurModeShieldDrop, kCurVisNoDi, 10, 6,
             60, 43, 25, 54, 8, 41, 23, 24, 32, 0},

            // 15: Shield Pressure
            {kOsdMaskShieldPressure, kOsdMaskShieldPressure,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions
                 | kCuratedAllowOlimar | kCuratedResetLayer2,
             0u, kHideLo2p & ~(1u << ui::pages::P_OLIMAR),
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             132, 7,
             kCurModeShieldPressure, kCurVisNoDi, 11, 4,
             60, 45, 25, 55, 8, 42, 23, 24, 32, 0},

            // 16: Grab Defense
            {kOsdMaskGrabDefense, kOsdMaskGrabDefense,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             143, 153,
             kCurModeGrabDefense, kCurVisFocused, 10, 4,
             60, 47, 25, 56, 8, 43, 23, 24, 32, 0},

            // 17: Footstool (D-Pad Up hard-bound to footstool -> drop kCmKeepDpadUp; Lab CPU control)
            {kOsdMaskFootstool, kOsdMaskFootstool,
             kDrillAllowBase | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions | kCuratedAllowOlimar, 0u,
             kHideLo2p & ~(1u << ui::pages::P_OLIMAR),
             kCmShowSuggested | kCmBlockSavestates
                 | kCmKeepDpadDown | kCmHasSub | kCmSanitizeCpuInit,
             157, 7,
             kCurModeFootstool, kCurVisNoDi, 4, 4,
             60, 50, 25, 7, 9, 50, 22, 24, 9, 0},

            // 18: Item Training (D-Pad Right hard-bound to Give Item -> omit kCmKeepSavestateDp;
            // dynamic solo/dummy Visuals + focus-aware Glide Toss OSD suppression)
            {kOsdMaskItemTraining, kOsdMaskItemTraining,
             kDrillAllowBase | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions | kCuratedAllowComboTrainer, 0u,
             kHideLo2p,
             kCmDynamicSolo | kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit,
             161, 0,
             kCurModeItemTraining, kCurVisSandbox, 8, 6,
             60, 57, 25, 59, 9, 54, 22, 24, 9, 0},

            // 19: Character Training (extra_char XCHR; Tab-0 supplied dynamically by active fighter drill)
            {kOsdMaskCharTraining2p, kOsdMaskCharTrainingSolo,
             kDrillAllowBase | kCuratedAllowGameSpeed, 0u,
             kHideLo2p,
             kCmDynamicSolo | kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit,
             0, 0,
             kCurModeCharTraining, kCurVisFocused, 0, 6,
             60, 61, 25, 7, 8, 10, 22, 24, 32, 0}
        };

        // Dynamic runtime page/option buffers hosted in Heaps::Network on Wii
        // so extra .bss stays lean (~1.8 KiB reclaimed).
        struct CuratedMenuNet {
            const ui::Page* pages[kCurPageCount];
            ui::Option mainOpts[kCurMaxMain];
            ui::Option visOpts[kCurMaxVis];
            ui::Option prefOpts[kCurMaxPref];
            ui::Option subOpts[kCurMaxSub];
            ui::Option auxOpts[kCurMaxAux];
            RowRef visSrcActive[kCurMaxVis];
            RowRef prefSrcActive[kCurMaxPref];
            ui::Page mainPage;
            ui::Page visualPage;
            ui::Page prefPage;
            ui::Page subPage;
            ui::Page auxPage;
            const char* tabLabels[kCurCatCount];
            ui::MenuAction railUtils[kCurUtilCount];
            u8 visCount;
            u8 prefCount;
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_SCEN)
#ifdef __MWERKS__
            char sdiRoutineBuf[4 * 20];
#else
            const char* sdiRoutinePtrs[kSdiMaxFighterRoutines];
#endif
            s16 sdiLabelsFtKind;
#endif
        };

        static CuratedMenuNet* s_net = NULL;
        static CuratedMenuNet s_netBuf;

        CuratedMenuNet* ensureNet()
        {
            if (s_net == NULL)
            {
                memset(&s_netBuf, 0, sizeof(s_netBuf));
                s_net = &s_netBuf;
            }
            return s_net;
        }

        void releaseNet()
        {
            s_net = NULL;
        }

        // Mutable runtime storage (only 1 curated mode active at a time).
        static u8 s_activeMode = kCurModeNone;
#if TM_CM_HAS_DRILLS
        static const BttMenuCallbacks* s_bttCb = NULL;
#endif
        static const CuratedModeCallbacks* s_curCb = NULL;
        static char s_resetLabel[12];
#if TM_CM_HAS_SCEN
        static char s_swapCpuLabel[12];
#endif

        static const u8 kCategoryPages[kCurCatCount] = {
            kCurPageMain, kCurPageVisuals, ui::pages::P_OSD_MENU, kCurPagePrefs
        };
        static ui::MenuScope s_scope;

        const CuratedModeDesc& activeDesc()
        {
            return kModeDescs[s_activeMode < kCurModeCount ? s_activeMode : 0];
        }

#if TM_CM_HAS_DRILLS
        bool isFreeOrInfiniteMode()
        {
            if (s_activeMode == kCurModeBtt)
            {
                return ui::menuScratch()[ui::kBttModeScratchOffset] == kBttModeScratchInfinite;
            }
            return true;
        }

        bool isFreeOrInfiniteAdvanceGate()
        {
            ui::menuScratch()[ui::kCtrlAdvScratchOffset] =
                main::advanceButtonStoredToUi(main::settings().controls.advanceButton);
            return isFreeOrInfiniteMode();
        }
#endif

        bool isSoloNow()
        {
            const CuratedModeDesc& d = activeDesc();
            if ((d.flags & kCmSoloDefault) != 0u)
            {
                return true;
            }
#if TM_CM_HAS_DRILLS || TM_CM_HAS_CHAR
            if ((d.flags & kCmDynamicSolo) != 0u)
            {
#if TM_CM_HAS_DRILLS
                const ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
                if (s_activeMode == kCurModeLCancel)
                {
                    return pm->lcancelTarget == 0u;
                }
                if (s_activeMode == kCurModeFloatDjc)
                {
                    return pm->floatDjcTarget == 0u;
                }
                if (s_activeMode == kCurModeItemTraining)
                {
                    return ui::pages::itemMenuState()->dummyMode == 0u;
                }
#endif
#if TM_CM_HAS_CHAR
                if (s_activeMode == kCurModeCharTraining && s_curCb != NULL && s_curCb->customIsSolo != NULL)
                {
                    return s_curCb->customIsSolo();
                }
#endif
            }
#endif
            return false;
        }

#if TM_CM_HAS_DRILLS
        int liveCpuFighterKind()
        {
            game::FighterRef ref;
            return game::findFighter(true, ref) ? game::fighterKind(ref.entryId, false) : -1;
        }

        bool psMoveEnabled()
        {
            if (ui::pages::practiceMenuState()->psAttackMode != 0u)
            {
                return false;
            }
            int k = liveCpuFighterKind();
            return k < 0 || findProjectileProfile(k) != NULL;
        }

        bool psShotHeightEnabled()
        {
            if (ui::pages::practiceMenuState()->psAttackMode != 0u)
            {
                return false;
            }
            int k = liveCpuFighterKind();
            if (k < 0)
            {
                return true;
            }
            const ProjectileProfile* p = findProjectileProfile(k);
            return p != NULL && !psMustGroundFire(*p);
        }
#endif

#if TM_CM_HAS_SCEN
        bool leniencyEnabled()
        {
            if (s_activeMode == kCurModeLedgetech
                && ui::pages::scenarioMenuState()->ledgetechTiming == kLtTimeHoldActive
                && !ledgetechIsOffstageDair(ui::pages::scenarioMenuState()->ledgetechAttack))
            {
                return false;
            }
            return true;
        }

        bool edgeguardOffenseEnabled()
        {
            return ui::pages::scenarioExtMenuState()->edgeguardRole == kEgRoleOffense;
        }

        bool edgeguardDefenseEnabled()
        {
            return ui::pages::scenarioExtMenuState()->edgeguardRole == kEgRoleDefense;
        }

        bool edgeguardOffenseSpawnEnabled()
        {
            return edgeguardOffenseEnabled() && ui::pages::scenarioMenuState()->edgeguardSetup == kEgSetupSpawn;
        }

        bool edgeguardDefenseSpawnEnabled()
        {
            return edgeguardDefenseEnabled() && ui::pages::scenarioMenuState()->edgeguardSetup == kEgSetupSpawn;
        }

        bool edgeguardLedgeOptEnabled()
        {
            return edgeguardOffenseEnabled() && ui::pages::cpuLabControl()
                   && ui::pages::scenarioMenuState()->edgeguardReset != kEgResetLedgeGrab;
        }

        bool edgeguardOffenseDiEnabled()
        {
            return edgeguardOffenseEnabled() && ui::pages::cpuLabControl();
        }

        bool edgeguardOffenseCustomDiEnabled()
        {
            return edgeguardOffenseDiEnabled() && main::settings().cpu.options.tdi == cpu::kTdiCustom;
        }

        bool shieldDefenseEnabled()
        {
            return ui::pages::scenarioMenuState()->shieldRole == 1u;
        }

        bool sdCustomMixEnabled()
        {
            return ui::pages::scenarioMenuState()->shieldDropAttack == kSdAtkCustomMix;
        }

        bool techchaseOffenseEnabled()
        {
            return ui::pages::techchaseDefMenuState()->role == kTcRoleOffense;
        }

        bool techchaseOffenseInvisDelayEnabled()
        {
            return techchaseOffenseEnabled()
                   && ui::pages::scenarioMenuState()->techInvisMode == main::kTechInvisCpu;
        }

        bool techchaseOffenseMixupWeightsEnabled()
        {
            return techchaseOffenseEnabled() && ui::pages::cpuLabControl();
        }

        bool techchaseDefenseEnabled()
        {
            return ui::pages::techchaseDefMenuState()->role == kTcRoleDefense;
        }

        bool comboEscapeDelayEnabled()
        {
            return main::settings().comboTrainer.postHitstunEscape != main::kComboEscapeNone;
        }
#endif

        bool subMenuHasEnabledRow()
        {
            if (s_net == NULL)
            {
                return false;
            }
            for (int i = 0; i < s_net->subPage.count; i++)
            {
                const ui::Option& o = s_net->subOpts[i];
                if (o.enabled == NULL || o.enabled())
                {
                    return true;
                }
            }
            return false;
        }

#if TM_CM_HAS_DRILLS
        void bttModeChanged()
        {
            u8 idx = ui::menuScratch()[ui::kBttModeScratchOffset];
            if (idx > 2u)
            {
                idx = 2u;
                ui::menuScratch()[ui::kBttModeScratchOffset] = idx;
            }
            if (s_bttCb != NULL && s_bttCb->onModeChanged != NULL)
            {
                s_bttCb->onModeChanged(static_cast<u8>(idx + 1u));
            }
        }

        void bttCameraChanged()
        {
            u8 cam = ui::menuScratch()[ui::kBttCameraScratchOffset] != 0u ? 1u : 0u;
            ui::menuScratch()[ui::kBttCameraScratchOffset] = cam;
            if (s_bttCb != NULL && s_bttCb->onCameraChanged != NULL)
            {
                s_bttCb->onCameraChanged(cam);
            }
        }

        void psMoveChanged()
        {
            if (s_curCb != NULL && s_curCb->onPsMoveChanged != NULL)
            {
                s_curCb->onPsMoveChanged();
            }
            else
            {
                main::extraScenarioCall(main::kScenarioPracticeChanged);
            }
        }
#endif

#if TM_CM_HAS_SCEN
        u8 activeCanonicalCpuGmKind()
        {
            ScenarioConfig tmp;
            memset(&tmp, 0, sizeof(tmp));
            tmp.preset = ui::pages::scenarioMenuState()->preset;
            const ui::pages::ScenarioExtMenuState* ext = ui::pages::scenarioExtMenuState();
            memcpy(&tmp.leniency, ext, sizeof(*ext));
            return scenarioCanonicalCpuGmKind(tmp);
        }

        void syncSwapCpuLabel()
        {
            u8 gm = activeCanonicalCpuGmKind();
            const char* name = scenarioCanonicalCpuName(gm);
            if (name == NULL)
            {
                s_swapCpuLabel[0] = '\0';
                return;
            }
            bool matched = s_curCb != NULL && s_curCb->isCanonicalCpuLoaded != NULL
                           && s_curCb->isCanonicalCpuLoaded();
            if (matched)
            {
                strcpy(s_swapCpuLabel, "Ready");
            }
            else
            {
                snprintf(s_swapCpuLabel, sizeof(s_swapCpuLabel), "%s", name);
            }
        }

        bool swapCpuEnabled()
        {
            return activeCanonicalCpuGmKind() != 0xFFu;
        }

        bool grabThrowModeEnabled()
        {
            u8 a = ui::pages::scenarioMenuState()->grabAction;
            return a >= kGrabActRandThrow && a <= kGrabActDThrow;
        }

        bool ccPercentEnabled()
        {
            return ui::pages::scenarioExtMenuState()->ccPreset != kCcSitCutoffRead;
        }

        void syncTechchaseSubpageTitle()
        {
            if (s_activeMode == kCurModeTechchase && s_net != NULL)
            {
                const char* subName = techchaseDefenseEnabled() ? curStr(25) : curStr(22);
                s_net->subPage.title = subName;
                for (u8 i = 0u; i < s_net->mainPage.count; i++)
                {
                    if (s_net->mainOpts[i].kind == ui::kKindMenu && s_net->mainOpts[i].max == kCurPageSub)
                    {
                        s_net->mainOpts[i].name = subName;
                        break;
                    }
                }
            }
        }

        void scenarioExtChanged()
        {
            main::extraScenarioCall(main::kScenarioChanged);
            syncSwapCpuLabel();
            syncTechchaseSubpageTitle();
        }

        void swapCanonicalCpuPressed()
        {
            main::extraScenarioCall(main::kScenarioSwapCanonicalCpu);
        }

        int liveCpuFtKindNow()
        {
            game::FighterRef cpuRef;
            return game::findFighter(true, cpuRef) ? game::fighterKind(cpuRef.entryId, false) : -1;
        }
#endif

        void syncSdiRoutineOption(int cpuFtKind)
        {
#if TM_CM_HAS_SCEN
            if (s_activeMode != kCurModeSdi || s_net == NULL || s_net->mainPage.count == 0u)
            {
                return;
            }
            u8 ids[kSdiMaxFighterRoutines];
            int cnt = sdiRoutinesForFighter(cpuFtKind, ids, kSdiMaxFighterRoutines);
            if (cnt <= 0)
            {
                ids[0] = kSdiRtDair;
                cnt = 1;
            }
            ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
            if (aux->sdiRoutine >= static_cast<u8>(cnt))
            {
                aux->sdiRoutine = 0u;
            }
            if (cpuFtKind >= 0)
            {
                aux->sdiMatchupPreset = sdiMatchupPresetForFighterRoutine(cpuFtKind, aux->sdiRoutine);
            }
#ifdef __MWERKS__
            char* dst = s_net->sdiRoutineBuf;
            u32 rem = sizeof(s_net->sdiRoutineBuf);
            for (int i = 0; i < cnt; i++)
            {
                const char* lbl = sdiRoutineLabel(ids[i]);
                u32 len = static_cast<u32>(strlen(lbl));
                if (len + 1u > rem)
                {
                    len = rem > 0u ? rem - 1u : 0u;
                }
                if (len > 0u) memcpy(dst, lbl, len);
                if (rem > 0u) { dst[len] = '\0'; dst += len + 1u; rem -= len + 1u; }
            }
            s_net->mainOpts[0].data = s_net->sdiRoutineBuf;
#else
            for (int i = 0; i < cnt; i++)
            {
                s_net->sdiRoutinePtrs[i] = sdiRoutineLabel(ids[i]);
            }
            s_net->mainOpts[0].data = s_net->sdiRoutinePtrs;
#endif
            s_net->mainOpts[0].max = static_cast<s16>(cnt - 1);
            s_net->sdiLabelsFtKind = static_cast<s16>(cpuFtKind);
            for (u8 i = 0u; i < kSdiMatchupPresetCount && i < s_net->auxPage.count; i++)
            {
                s_net->auxOpts[i].data = (aux->sdiMatchupPreset == i) ? curStr(72) : NULL;
            }
#else
            (void)cpuFtKind;
#endif
        }

#if TM_CM_HAS_SCEN
        void sdiRoutineChanged()
        {
            int cpuFt = liveCpuFtKindNow();
            if (cpuFt >= 0)
            {
                ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
                aux->sdiMatchupPreset = sdiMatchupPresetForFighterRoutine(cpuFt, aux->sdiRoutine);
            }
            main::extraScenarioCall(main::kScenarioChanged);
        }

        void pickSdiMatchupPreset(u8 idx)
        {
            const SdiMatchupPresetDesc* pd = sdiMatchupPresetAt(idx);
            if (pd == NULL)
            {
                return;
            }
            ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
            aux->sdiMatchupPreset = idx;
            aux->sdiRoutine = pd->routineSlot;
            main::extraScenarioCall(main::kScenarioSwapCanonicalCpu);
        }

        void sdiPresetPick0() { pickSdiMatchupPreset(0u); }
        void sdiPresetPick1() { pickSdiMatchupPreset(1u); }
        void sdiPresetPick2() { pickSdiMatchupPreset(2u); }
        void sdiPresetPick3() { pickSdiMatchupPreset(3u); }
        void sdiPresetPick4() { pickSdiMatchupPreset(4u); }
        void sdiPresetPick5() { pickSdiMatchupPreset(5u); }
        void sdiPresetPick6() { pickSdiMatchupPreset(6u); }
        void sdiPresetPick7() { pickSdiMatchupPreset(7u); }
        void sdiPresetPick8() { pickSdiMatchupPreset(8u); }
        void sdiPresetPick9() { pickSdiMatchupPreset(9u); }
#endif

#if TM_CM_HAS_DRILLS
        void itemFocusChanged()
        {
            ui::pages::ItemMenuState* im = ui::pages::itemMenuState();
            if (im->focus == 4u)
            {
                im->dummyMode = 3u; // Z-Juggling auto-enables Juggle CPU
            }
            main::extraScenarioCall(main::kScenarioPracticeChanged);
        }

        void itemOptionChanged()
        {
            main::extraScenarioCall(main::kScenarioPracticeChanged);
        }
#endif

#if TM_CM_HAS_SCEN
        void tcMoveCpuPressed()
        {
            lab::closeMenu();
            main::extraScenarioCall(main::kScenarioTechchaseMoveCpu);
        }

        void tcMoveHmnPressed()
        {
            lab::closeMenu();
            main::extraScenarioCall(main::kScenarioTechchaseMoveHmn);
        }
#endif

        void invokeRestart()
        {
#if TM_CM_HAS_DRILLS
            if (s_activeMode == kCurModeBtt)
            {
                if (s_bttCb != NULL && s_bttCb->onRestartRun != NULL)
                {
                    s_bttCb->onRestartRun();
                }
            }
            else
#endif
            if (s_curCb != NULL && s_curCb->onRestartRun != NULL)
            {
                s_curCb->onRestartRun();
            }
#if TM_CM_HAS_SCEN
            else if ((activeDesc().flags & kCmIsScenario) != 0u)
            {
                main::extraScenarioCall(main::kScenarioResetNow);
            }
#endif
        }

        void restartFromRow()
        {
            lab::closeMenu();
            invokeRestart();
        }

        void restartFromZ()
        {
            invokeRestart();
        }

        void clearResetConfirm()
        {
            s_resetLabel[0] = '\0';
        }

        void resetSettingsPressed()
        {
            if (s_resetLabel[0] == '\0')
            {
                strcpy(s_resetLabel, "A: Confirm");
                return;
            }
            s_resetLabel[0] = '\0';
#if TM_CM_HAS_DRILLS
            if (s_activeMode == kCurModeBtt)
            {
                if (s_bttCb != NULL && s_bttCb->onResetSettings != NULL)
                {
                    s_bttCb->onResetSettings();
                }
            }
            else
#endif
            if (s_curCb != NULL && s_curCb->onResetSettings != NULL)
            {
                s_curCb->onResetSettings();
            }
        }

#if (TM_CM_HAS_SCEN || TM_CM_HAS_DRILLS) && !(defined(TM_MODULE_EXTRA) && defined(__MWERKS__))
        TM_LABELS_BEGIN(kSynthChoiceBlob)
            TM_L("Timed 30s") TM_L("Timed 60s") TM_L("Infinite")
            TM_L("Targets") TM_L("Follow P1")
            TM_L("Still") TM_L("Pace")
            TM_L("Forgiving") TM_L("Normal") TM_L("Strict")
            TM_L("") TM_L("") TM_L("") TM_L("") TM_L("") TM_L("")
            TM_L("") TM_L("") TM_L("") TM_L("")
            TM_L("") TM_L("") TM_L("") TM_L("") TM_L("")
            TM_L("") TM_L("") TM_L("") TM_L("")
            TM_L("Marth Uair") TM_L("Roy Uair") TM_L("Fox Uair") TM_L("Custom")
            TM_L("Close Pressure") TM_L("CPU Dash-In") TM_L("Attack vs Grab") TM_L("CC Cutoff %")
            TM_L("D-Tilt") TM_L("F-Tilt") TM_L("Mix")
            TM_L("0%") TM_L("15%") TM_L("30%") TM_L("50%")
            TM_L("Auto") TM_L("Survival") TM_L("Away") TM_L("In")
            TM_L("Instant") TM_L("Pummel") TM_L("Hold") TM_L("Random")
            TM_L("F-Tilt") TM_L("Dash Attack") TM_L("Mix")
            TM_L("Free Item Lab") TM_L("Aerial Glide Toss") TM_L("Ground Glide Toss")
            TM_L("Plat Z-Drop") TM_L("Z-Juggling")
            TM_L("Auto") TM_L("Banana Peel") TM_L("Peach Turnip") TM_L("Link Bomb")
            TM_L("Snake Grenade") TM_L("Bob-omb") TM_L("Mr. Saturn") TM_L("Capsule") TM_L("Home-Run Bat")
            TM_L("On Empty") TM_L("Manual")
            TM_L("Off") TM_L("Stand") TM_L("Shield") TM_L("Juggle CPU")
            TM_L("Off") TM_L("+-6%") TM_L("+-14%") TM_L("+-25%")
            TM_L("Offense") TM_L("Defense")
            TM_L("Mix") TM_L("Hold Ledge") TM_L("Smash Ledge") TM_L("Offstage Aerial") TM_L("Stage Control")
            TM_L("Available") TM_L("Spent") TM_L("Random")
            TM_L("Reaction Grab") TM_L("Delayed Regrab") TM_L("Punish Attack") TM_L("Mixup")
            TM_L("Pokes") TM_L("Dash & Aerials") TM_L("Full Mix") TM_L("Jab")
            TM_L("D-Tilt") TM_L("F-Tilt") TM_L("Dash Attack") TM_L("SHFFL Aerial")
            TM_L("0%") TM_L("15%") TM_L("30%") TM_L("50%") TM_L("Current %")
            TM_L("Off") TM_L("Varied")
            TM_L("Normal") TM_L("Infinite")
            TM_L("On") TM_L("Off")
            TM_L("Drop to Ledge") TM_L("On Ledge")
            TM_L("Off") TM_L("+-1f") TM_L("+-2f") TM_L("+-3f") TM_L("+-5f")
        TM_LABELS_END
        TM_LABELS_ASSERT(kSynthChoiceBlob, 119, tm_synth_choice_blob_count);
#endif
#if TM_CM_HAS_SCEN || TM_CM_HAS_DRILLS
#ifndef TM_MODULE_EXTRA
        static const char kSynthNames[] =
            "Mode\0Camera\0CPU Movement\0Difficulty\0Preset\0Lucas Setup\0"
            "CPU Move\0P1 Damage\0DI Goal\0Throw Mixup\0Load Preset CPU\0"
            "Focus\0Item\0Auto-Refill\0Practice Dummy\0Move CPU\0Move Player\0"
            "Random %\0Random Delay\0Role\0CPU Edgeguard\0P1 Double Jump\0"
            "CPU Style\0CPU Reaction\0Situation\0CPU Attacks\0Item Fuse\0"
            "Short-Hop 1f Grace\0Start\0Escape Delay";
#endif

        const char* synthName(u8 idx)
        {
#ifdef TM_MODULE_EXTRA
            return extraString(kExtraStrSynthNames, idx);
#else
            return nulStrAt(kSynthNames, idx);
#endif
        }
#endif

        ui::Option buildSynthOption(u8 synthId, const CuratedModeDesc& d)
        {
            ui::Option o;
            memset(&o, 0, sizeof(o));
#if TM_CM_HAS_SCEN || TM_CM_HAS_DRILLS
            struct ChoiceDesc {
                u8 synthId, flags, off, count, def, nameIdx, cbIdx, enIdx, lblIdx;
            };
#if TM_CM_HAS_SCEN
            static const u8 kScen = ui::pages::kScenarioScratchOffset;
            static const u8 kExt = ui::pages::kScenarioExtScratchOffset;
            static const u8 kTcd = ui::kTechchaseDefScratchOffset;
            static const u8 kAux = ui::kScenarioAuxScratchOffset;
#endif
#if TM_CM_HAS_DRILLS
            static const u8 kItm = ui::kItemScratchOffset;
#endif
            static const ChoiceDesc kChoices[] = {
#if TM_CM_HAS_DRILLS
                {kSynthBttMode, ui::kFlagScratch, ui::kBttModeScratchOffset, 3, kBttModeScratchTimed60, 0, 1, 0, 0},
                {kSynthBttCam, ui::kFlagScratch, ui::kBttCameraScratchOffset, 2, 0, 1, 2, 0, 3},
                {kSynthPsMove, ui::kFlagScratch | ui::kFlagHideWhenDisabled, ui::kPsMoveScratchOffset, 2, 0, 2, 3, 1, 5},
                {kSynthItemFocus, ui::kFlagScratch, kItm + offsetof(ui::pages::ItemMenuState, focus), 5, 0, 11, 5, 0, 55},
                {kSynthItemChoice, ui::kFlagScratch, kItm + offsetof(ui::pages::ItemMenuState, itemChoice), 9, 0, 12, 6, 0, 60},
                {kSynthItemRefill, ui::kFlagScratch, kItm + offsetof(ui::pages::ItemMenuState, refillMode), 2, 0, 13, 6, 0, 69},
                {kSynthItemDummy, ui::kFlagScratch, kItm + offsetof(ui::pages::ItemMenuState, dummyMode), 4, 0, 14, 6, 0, 71},
                {kSynthItemFuse, ui::kFlagScratch, ui::kItemFuseScratchOffset, 2, 0, 26, 6, 0, 108},
                {kSynthLedgeStart, ui::kFlagScratch, ui::kLedgeStartScratchOffset, kLedgeStartCount, kLedgeStartDrop, 28, 3, 0, 112},
#endif
#if TM_CM_HAS_SCEN
                {kSynthLeniency, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, leniency), 3, 1, 3, 4, 5, 7},
                {kSynthSlidePreset, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, slideOffPreset), kSlidePresetCount, 0, 4, 4, 0, 29},
                {kSynthCcPreset, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, ccPreset), kCcSitCount, 0, 24, 4, 0, 33},
                {kSynthCcMove, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, ccMove), kCcAtkCount, 0, 25, 4, 0, 93},
                {kSynthCcRandomDelay, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, ccRandomDelay), 2, 0, 18, 4, 0, 106},
                {kSynthCcPercent, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, ccPercent), kCcPctCount, 1, 7, 4, 3, 101},
                {kSynthGrabDiGoal, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, grabDiGoal), kGrabDiGoalCount, 0, 8, 4, 2, 44},
                {kSynthGrabMixup, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, grabMixup), kGrabMixCount, 0, 9, 4, 2, 48},
                {kSynthRandomPercent, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, randomPercent), 4, 0, 17, 4, 0, 75},
                {kSynthEgRole, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, edgeguardRole), kEgRoleCount, 0, 19, 4, 0, 79},
                {kSynthEgCpuGuard, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, edgeguardCpuGuard), kEgCpuGuardCount, 0, 20, 4, 6, 81},
                {kSynthEgP1Dj, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kScen + offsetof(ui::pages::ScenarioMenuState, edgeguardDj), kEgDjCount, 0, 21, 4, 7, 86},
                {kSynthTcRole, ui::kFlagScratch, kTcd + offsetof(ui::pages::TechchaseDefMenuState, role), kTcRoleCount, 0, 19, 4, 0, 79},
                {kSynthTcDefStyle, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kTcd + offsetof(ui::pages::TechchaseDefMenuState, chaserStyle), 4, 0, 22, 4, 8, 89},
                {kSynthComboEscRandDelay, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kAux + offsetof(ui::pages::ScenarioAuxMenuState, comboEscapeRandomDelay), 5, 0, 18, 0, 9, 114}
#endif
            };
            static void (*const kCbs[7])() = {
                NULL,
#if TM_CM_HAS_DRILLS
                bttModeChanged, bttCameraChanged, psMoveChanged,
#else
                NULL, NULL, NULL,
#endif
#if TM_CM_HAS_SCEN
                scenarioExtChanged,
#else
                NULL,
#endif
#if TM_CM_HAS_DRILLS
                itemFocusChanged, itemOptionChanged
#else
                NULL, NULL
#endif
            };
            static bool (*const kEns[10])() = {
                NULL,
#if TM_CM_HAS_DRILLS
                psMoveEnabled,
#else
                NULL,
#endif
#if TM_CM_HAS_SCEN
                grabThrowModeEnabled, ccPercentEnabled, NULL, leniencyEnabled,
                edgeguardDefenseEnabled, edgeguardDefenseSpawnEnabled, techchaseDefenseEnabled,
                comboEscapeDelayEnabled
#else
                NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
#endif
            };
            static const int kChoiceCount = static_cast<int>(sizeof(kChoices) / sizeof(kChoices[0]));
            for (int i = 0; i < kChoiceCount; i++)
            {
                if (kChoices[i].synthId == synthId)
                {
                    o.kind = ui::kKindChoice;
                    o.flags = kChoices[i].flags;
                    o.offset = kChoices[i].off;
                    o.min = TM_CHOICE_LO;
                    o.max = static_cast<s16>(kChoices[i].count - 1);
                    o.def = kChoices[i].def;
                    o.name = synthName(kChoices[i].nameIdx);
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
                    o.data = extraString(kExtraStrSynthChoices, kChoices[i].lblIdx);
#elif defined(__MWERKS__)
                    o.data = nulStrAt(kSynthChoiceBlob, kChoices[i].lblIdx);
#else
                    o.data = &kSynthChoiceBlob[kChoices[i].lblIdx];
#endif
                    o.onChange = kCbs[kChoices[i].cbIdx];
                    o.enabled = kEns[kChoices[i].enIdx];
                    return o;
                }
            }
#endif
            switch (synthId)
            {
#if TM_CM_HAS_SCEN
            case kSynthSwapCpu:
                o.kind = ui::kKindFunc;
                o.flags = ui::kFlagHideWhenDisabled;
                o.name = synthName(10);
                o.data = s_swapCpuLabel;
                o.onChange = swapCanonicalCpuPressed;
                o.enabled = swapCpuEnabled;
                break;
#endif
            case kSynthRestart:
                o.kind = ui::kKindFunc;
                o.name = curStr(d.restartLblStrIdx);
                o.onChange = restartFromRow;
                break;
            case kSynthSubMenu:
                o.kind = ui::kKindMenu;
                o.flags = ui::kFlagHideWhenDisabled;
                o.max = kCurPageSub;
#if TM_CM_HAS_SCEN
                o.name = (s_activeMode == kCurModeTechchase && techchaseDefenseEnabled())
                             ? curStr(25)
                             : curStr(d.subTitleStrIdx);
#else
                o.name = curStr(d.subTitleStrIdx);
#endif
                o.enabled = subMenuHasEnabledRow;
                break;
#if TM_CM_HAS_SCEN
            case kSynthLinkCpu:
                o.kind = ui::kKindMenu;
                o.max = ui::pages::P_CPU;
                o.name = curStr(33);
                break;
            case kSynthLinkStageCast:
                o.kind = ui::kKindMenu;
                o.max = ui::pages::P_STAGE_CAST;
                o.name = curStr(34);
                break;
#endif
#if TM_CM_HAS_SCEN || TM_CM_HAS_DRILLS
            case kSynthLinkOlimar:
                o.kind = ui::kKindMenu;
                o.flags = ui::kFlagHideWhenDisabled;
                o.max = ui::pages::P_OLIMAR;
                o.name = curStr(73);
                o.enabled = main::extraOlimarRows;
                break;
#endif
            case kSynthResetMode:
                o.kind = ui::kKindFunc;
                o.flags = ui::kFlagTabsOnly;
                o.name = curStr(d.resetLblStrIdx);
                o.data = s_resetLabel;
                o.onChange = resetSettingsPressed;
                break;
#if TM_CM_HAS_SCEN
            case kSynthTcMoveCpu:
                o.kind = ui::kKindFunc;
                o.name = synthName(15);
                o.onChange = tcMoveCpuPressed;
                break;
            case kSynthTcMoveHmn:
                o.kind = ui::kKindFunc;
                o.name = synthName(16);
                o.onChange = tcMoveHmnPressed;
                break;
            case kSynthShieldDefDelay:
                o.kind = ui::kKindToggle;
                o.flags = ui::kFlagScratch | ui::kFlagHideWhenDisabled;
                o.offset = static_cast<u16>(kExt + offsetof(ui::pages::ScenarioExtMenuState, shieldDefRandomDelay));
                o.min = 0;
                o.max = 1;
                o.def = 0;
                o.name = synthName(18);
                o.onChange = scenarioExtChanged;
                o.enabled = shieldDefenseEnabled;
                break;
            case kSynthTcDefReact:
                o.kind = ui::kKindInt;
                o.flags = ui::kFlagScratch | ui::kFlagHideWhenDisabled;
                o.offset = static_cast<u16>(kTcd + offsetof(ui::pages::TechchaseDefMenuState, reactionDelay));
                o.min = 14;
                o.max = 22;
                o.def = 16;
                o.name = synthName(23);
                o.data = "%df";
                o.onChange = scenarioExtChanged;
                o.enabled = techchaseDefenseEnabled;
                break;
#endif
#if TM_CM_HAS_DRILLS
            case kSynthWdShGrace:
                o.kind = ui::kKindChoice;
                o.flags = ui::kFlagBit;
                o.offset = static_cast<u16>(TM_FIELD(osdPresets.flags));
                o.min = main::kOsdFlagWdNoShGrace;
                o.max = 1;
                o.def = 0;
                o.name = synthName(27);
#if defined(TM_MODULE_EXTRA) && defined(__MWERKS__)
                o.data = extraString(kExtraStrSynthChoices, 110);
#elif defined(__MWERKS__)
                o.data = nulStrAt(kSynthChoiceBlob, 110);
#else
                o.data = &kSynthChoiceBlob[110];
#endif
                break;
#endif
#if TM_CM_HAS_SCEN
            case kSynthSdEditMix:
                o.kind = ui::kKindMenu;
                o.flags = ui::kFlagHideWhenDisabled;
                o.max = kCurPageAux;
                o.name = curStr(62);
                o.enabled = sdCustomMixEnabled;
                break;
            case kSynthSdiRoutine:
                o.kind = ui::kKindChoice;
                o.flags = ui::kFlagScratch;
                o.offset = static_cast<u16>(
                    ui::kScenarioAuxScratchOffset + offsetof(ui::pages::ScenarioAuxMenuState, sdiRoutine));
                o.min = TM_CHOICE_LO;
                o.max = 0;
                o.def = 0;
                o.name = curStr(69);
                o.onChange = sdiRoutineChanged;
                break;
            case kSynthSdiMatchup:
                o.kind = ui::kKindMenu;
                o.max = kCurPageAux;
                o.name = curStr(70);
                break;
            case kSynthSlideTimingCue:
                o.kind = ui::kKindToggle;
                o.flags = ui::kFlagScratch;
                o.offset = static_cast<u16>(
                    ui::kScenarioAuxScratchOffset + offsetof(ui::pages::ScenarioAuxMenuState, slideTimingCue));
                o.min = 0;
                o.max = 1;
                o.def = 1;
                o.name = curStr(71);
                o.onChange = scenarioExtChanged;
                break;
            case kSynthComboEscDelay:
                o.kind = ui::kKindInt;
                o.flags = ui::kFlagScratch | ui::kFlagHideWhenDisabled;
                o.offset = static_cast<u16>(
                    ui::kScenarioAuxScratchOffset + offsetof(ui::pages::ScenarioAuxMenuState, comboEscapeDelay));
                o.min = 0;
                o.max = 15;
                o.def = 0;
                o.name = synthName(29);
                o.data = "%df";
                o.enabled = comboEscapeDelayEnabled;
                break;
#endif
            default:
                break;
            }
            return o;
        }

        ui::Option resolveRowRef(const ui::Page* const* base, RowRef ref, const CuratedModeDesc& d)
        {
            if (ref.page == kSynthPage)
            {
                return buildSynthOption(ref.row, d);
            }
            return base[ref.page]->options[ref.row];
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void populateComposedPages(CuratedMenuNet& net, const ui::Page* const* base, const CuratedModeDesc& d)
        {
#if TM_CM_HAS_DRILLS
            const bool gateSpeed = (d.flags & kCmGateSpeedByMode) != 0u;
#endif
            // 1. Tab 0 Main page
            net.tabLabels[0] = NULL;
#if TM_CM_HAS_CHAR
            if (s_activeMode == kCurModeCharTraining && s_curCb != NULL && s_curCb->populateCustomMain != NULL)
            {
                const char* customTab = NULL;
                const char* customTitle = NULL;
                u8 customCnt = s_curCb->populateCustomMain(net.mainOpts, static_cast<u8>(kCurMaxMain - 3),
                                                           &customTab, &customTitle);
                if (customCnt > static_cast<u8>(kCurMaxMain - 3))
                {
                    customCnt = static_cast<u8>(kCurMaxMain - 3);
                }
                net.mainOpts[customCnt++] = buildSynthOption(kSynthSubMenu, d);
                net.mainOpts[customCnt++] = buildSynthOption(kSynthRestart, d);
                net.mainOpts[customCnt++] = base[ui::pages::P_STAGE_CAST]->options[0]; // Fighter Swap >
                net.tabLabels[0] = curStr(d.tab0StrIdx);
                net.mainPage.title = customTitle != NULL ? customTitle : curStr(d.titleStrIdx);
                net.mainPage.options = net.mainOpts;
                net.mainPage.count = customCnt;
            }
            else
#endif
            {
                int mCnt = d.mainCount <= kCurMaxMain ? d.mainCount : kCurMaxMain;
                for (int i = 0; i < mCnt; i++)
                {
                    RowRef rr = kRowPool[d.mainStart + i];
                    ui::Option o = resolveRowRef(base, rr, d);
#if TM_CM_HAS_DRILLS
                    if (gateSpeed && rr.page == ui::pages::P_GENERAL && (rr.row == 5 || rr.row == 4))
                    {
                        o.flags &= static_cast<u8>(~ui::kFlagHideWhenDisabled);
                        o.enabled = isFreeOrInfiniteMode;
                    }
                    else if (s_activeMode == kCurModePowershield && rr.page == ui::pages::P_SCENARIOS && rr.row == 46)
                    {
                        o.enabled = psShotHeightEnabled;
                    }
                    else if (s_activeMode == kCurModeFootstool && rr.page == ui::pages::P_CPU && rr.row == 3)
                    {
                        o.max = 3; // Stand / Shield / Crouch / Jump
                    }
#endif
#if TM_CM_HAS_SCEN
                    if (s_activeMode == kCurModeEdgeguard)
                    {
                        if (rr.page == ui::pages::P_SCENARIOS)
                        {
                            if (rr.row == 22)
                            {
                                o.flags |= ui::kFlagHideWhenDisabled;
                                o.enabled = edgeguardOffenseSpawnEnabled;
                            }
                            else if (rr.row == 23)
                            {
                                o.flags |= ui::kFlagHideWhenDisabled;
                                o.enabled = edgeguardOffenseEnabled;
                            }
                        }
                        else if (rr.page == ui::pages::P_CPU && rr.row == 4)
                        {
                            o.flags |= ui::kFlagHideWhenDisabled;
                            o.enabled = edgeguardOffenseDiEnabled;
                        }
                        else if (rr.page == ui::pages::P_CPU && rr.row == 5)
                        {
                            o.flags |= ui::kFlagHideWhenDisabled;
                            o.enabled = edgeguardOffenseCustomDiEnabled;
                        }
                    }
                    else if (s_activeMode == kCurModeTechchase && rr.page == ui::pages::P_SCENARIOS
                             && (rr.row == 3 || rr.row == 10 || rr.row == 11 || rr.row == 12 || rr.row == 18))
                    {
                        o.flags |= ui::kFlagHideWhenDisabled;
                        o.enabled = techchaseOffenseEnabled;
                    }
#endif
                    net.mainOpts[i] = o;
                }
                net.mainPage.title = curStr(d.titleStrIdx);
                net.mainPage.options = net.mainOpts;
                net.mainPage.count = static_cast<u8>(mCnt);
            }

            // 2. Overflow / Subpage Subpage (all drills and scenarios)
            int sCnt = d.subCount <= kCurMaxSub ? d.subCount : kCurMaxSub;
            for (int i = 0; i < sCnt; i++)
            {
                RowRef rr = kRowPool[d.subStart + i];
                ui::Option o = resolveRowRef(base, rr, d);
#if TM_CM_HAS_DRILLS
                if (gateSpeed && rr.page == ui::pages::P_GENERAL && (rr.row == 5 || rr.row == 4))
                {
                    o.flags &= static_cast<u8>(~ui::kFlagHideWhenDisabled);
                    o.enabled = isFreeOrInfiniteMode;
                }
#endif
#if TM_CM_HAS_SCEN
                if (s_activeMode == kCurModeEdgeguard)
                {
                    if (rr.page == ui::pages::P_CPU && rr.row == 16)
                    {
                        o.flags |= ui::kFlagHideWhenDisabled;
                        o.enabled = edgeguardLedgeOptEnabled;
                    }
                    else if (rr.page == ui::pages::P_CPU && rr.row == 0)
                    {
                        o.flags |= ui::kFlagHideWhenDisabled;
                        o.enabled = edgeguardOffenseEnabled;
                    }
                    else if (rr.page == ui::pages::P_GENERAL && rr.row == 0)
                    {
                        o.flags |= ui::kFlagHideWhenDisabled;
                        o.enabled = edgeguardDefenseEnabled;
                    }
                }
                if (s_activeMode == kCurModeTechchase)
                {
                    if ((rr.page == kSynthPage && (rr.row == kSynthTcMoveCpu || rr.row == kSynthTcMoveHmn
                                                   || rr.row == kSynthRandomPercent))
                        || (rr.page == ui::pages::P_SCENARIOS && (rr.row == 3 || (rr.row >= 13 && rr.row <= 17)))
                        || (rr.page == ui::pages::P_TECH && rr.row == 7))
                    {
                        o.flags |= ui::kFlagHideWhenDisabled;
                        o.enabled = (rr.page == ui::pages::P_SCENARIOS && rr.row == 15)
                                        ? techchaseOffenseInvisDelayEnabled
                                        : ((rr.page == ui::pages::P_TECH && rr.row == 7)
                                               ? techchaseOffenseMixupWeightsEnabled
                                               : techchaseOffenseEnabled);
                    }
                }
                if (s_activeMode == kCurModeCc && rr.page == kSynthPage && rr.row == kSynthRandomPercent)
                {
                    o.flags |= ui::kFlagHideWhenDisabled;
                    o.enabled = ccPercentEnabled;
                }
#endif
                net.subOpts[i] = o;
            }
#if TM_CM_HAS_SCEN
            net.subPage.title = (s_activeMode == kCurModeTechchase && techchaseDefenseEnabled())
                                    ? curStr(25)
                                    : curStr(d.subTitleStrIdx);
#else
            net.subPage.title = curStr(d.subTitleStrIdx);
#endif
            net.subPage.options = net.subOpts;
            net.subPage.count = static_cast<u8>(sCnt);

            // 3. Tab 1 Visuals page (Track-1 clean + single quiet Debug & Collision door)
            const RowRef* vSrc = kVisNoDiSrc;
            int vCnt = 10;
            switch (d.visualsKind)
            {
            case kCurVisFocused:
                vSrc = kVisFocusedSrc;
                vCnt = 11;
                break;
            case kCurVisSandbox:
                vSrc = kVisSandboxSrc;
                vCnt = 12;
                break;
            default:
                break;
            }
            net.visCount = static_cast<u8>(vCnt);
            for (int i = 0; i < vCnt; i++)
            {
                net.visSrcActive[i] = vSrc[i];
                net.visOpts[i] = resolveRowRef(base, vSrc[i], d);
            }
            net.visualPage.title = curStr(27);
            net.visualPage.options = net.visOpts;
            net.visualPage.count = net.visCount;

            // 4. Tab 3 Prefs page (dynamically composed from descriptor flags)
            int pCnt = 0;
            const RowRef kFixedHead[5] = {
                {ui::pages::P_CONTROLS, 6},  // Menu Style
                {ui::pages::P_CONTROLS, 7},  // Menu Accent
                {ui::pages::P_DISPLAY, 11},  // Colorblind Mode
                {ui::pages::P_CONTROLS, 8},  // Drill Success Sound
                {ui::pages::P_CONTROLS, 9}   // Drill Miss Sound
            };
            for (int i = 0; i < 5; i++)
            {
                net.prefSrcActive[pCnt] = kFixedHead[i];
                net.prefOpts[pCnt] = base[kFixedHead[i].page]->options[kFixedHead[i].row];
                pCnt++;
            }
            if ((d.flags & kCmKeepDpadUp) != 0u)
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = 2; // D-Pad Up
                net.prefOpts[pCnt] = base[ui::pages::P_CONTROLS]->options[2];
                pCnt++;
            }
            if ((d.flags & kCmKeepDpadDown) != 0u)
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = 3; // D-Pad Down
                ui::Option o = base[ui::pages::P_CONTROLS]->options[3];
#if TM_CM_HAS_DRILLS
                if (gateSpeed)
                {
                    o.flags |= ui::kFlagHideWhenDisabled;
                    o.enabled = isFreeOrInfiniteMode;
                }
#endif
                net.prefOpts[pCnt] = o;
                pCnt++;
            }
            if ((d.flags & kCmKeepSavestateDp) != 0u)
            {
                for (u8 r = 4; r <= 5; r++) // D-Pad Left / Right
                {
                    net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                    net.prefSrcActive[pCnt].row = r;
                    net.prefOpts[pCnt] = base[ui::pages::P_CONTROLS]->options[r];
                    pCnt++;
                }
            }
            // Frame Advance Button (0), plus optional Frame Rewind Button (1 on Combo Lab).
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = 0;
                ui::Option o = base[ui::pages::P_CONTROLS]->options[0];
#if TM_CM_HAS_DRILLS
                if (gateSpeed)
                {
                    o.flags |= ui::kFlagHideWhenDisabled;
                    o.enabled = isFreeOrInfiniteAdvanceGate;
                }
#endif
                net.prefOpts[pCnt] = o;
                pCnt++;
            }
            if ((d.flags & kCmKeepSavestateDp) != 0u)
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = 1; // Frame Rewind Button (Combo Lab)
                net.prefOpts[pCnt] = base[ui::pages::P_CONTROLS]->options[1];
                pCnt++;
            }
            // Top-Tabs parity utility rows: Reset <Mode> Settings, Credits, Return to Mode Select.
            net.prefSrcActive[pCnt].page = kSynthPage;
            net.prefSrcActive[pCnt].row = kSynthResetMode;
            net.prefOpts[pCnt] = buildSynthOption(kSynthResetMode, d);
            pCnt++;

            net.prefSrcActive[pCnt].page = ui::pages::P_GENERAL;
            net.prefSrcActive[pCnt].row = 13; // Credits
            net.prefOpts[pCnt] = base[ui::pages::P_GENERAL]->options[13];
            pCnt++;

            net.prefSrcActive[pCnt].page = ui::pages::P_GENERAL;
            net.prefSrcActive[pCnt].row = 14; // Return to Mode Select
            net.prefOpts[pCnt] = base[ui::pages::P_GENERAL]->options[14];
            pCnt++;

            net.prefCount = static_cast<u8>(pCnt);
            net.prefPage.title = curStr(49);
            net.prefPage.options = net.prefOpts;
            net.prefPage.count = net.prefCount;

            // 5. Mode-specific auxiliary subpage (Shield Drop Edit Attack Mix / SDI Matchup Presets)
            net.auxPage.title = curStr(0);
            net.auxPage.options = net.auxOpts;
            net.auxPage.count = 0u;
#if TM_CM_HAS_SCEN
            if (s_activeMode == kCurModeShieldDrop)
            {
                const u16 mixOff = static_cast<u16>(
                    ui::kScenarioAuxScratchOffset + offsetof(ui::pages::ScenarioAuxMenuState, shieldDropMixMask));
                for (int i = 0; i < kSdResMoveCount; i++)
                {
                    ui::Option o;
                    memset(&o, 0, sizeof(o));
                    o.kind = ui::kKindToggle;
                    o.flags = ui::kFlagScratch | ui::kFlagBit;
                    o.offset = mixOff;
                    o.min = static_cast<s16>(1u << i);
                    o.max = 1;
                    o.def = 0; // highlights active ON moves green cleanly
                    o.name = curStr(63 + i);
                    o.onChange = scenarioExtChanged;
                    net.auxOpts[i] = o;
                }
                net.auxPage.title = curStr(62);
                net.auxPage.count = kSdResMoveCount;
            }
            else if (s_activeMode == kCurModeSdi)
            {
                static void (*const kSdiPickers[kSdiMatchupPresetCount])() = {
                    sdiPresetPick0, sdiPresetPick1, sdiPresetPick2, sdiPresetPick3, sdiPresetPick4,
                    sdiPresetPick5, sdiPresetPick6, sdiPresetPick7, sdiPresetPick8, sdiPresetPick9
                };
                for (u8 i = 0u; i < kSdiMatchupPresetCount; i++)
                {
                    const SdiMatchupPresetDesc* pd = sdiMatchupPresetAt(i);
                    ui::Option o;
                    memset(&o, 0, sizeof(o));
                    o.kind = ui::kKindFunc;
                    o.name = pd != NULL ? pd->label : curStr(70);
                    o.onChange = kSdiPickers[i];
                    net.auxOpts[i] = o;
                }
                net.auxPage.title = curStr(70);
                net.auxPage.count = kSdiMatchupPresetCount;
                net.sdiLabelsFtKind = -2;
            }
#endif
        }

        void syncDynamicScope()
        {
            if (s_activeMode == kCurModeNone)
            {
                return;
            }
            const CuratedModeDesc& d = activeDesc();
            bool solo = isSoloNow();
            s_scope.soloP1Values = solo;
            s_scope.allowedOsdMask = solo ? d.allowedOsdMaskSolo : d.allowedOsdMask;
#if TM_CM_HAS_DRILLS
            if (s_activeMode == kCurModeItemTraining)
            {
                u8 focus = ui::pages::itemMenuState()->focus;
                if (focus == 1u || focus == 2u)
                {
                    // Suppress redundant Glide Toss / Items OSD during AGT & Grounded Glide Toss
                    // (already shown live on the monochrome Timing Strip + Panel B).
                    s_scope.allowedOsdMask &= ~ui::kSugItemThrow;
                }
            }
#endif
            s_scope.blockDpadDownFa = (d.flags & kCmBlockDpadDownAlways) != 0u;
#if TM_CM_HAS_SCEN
            syncSwapCpuLabel();
            syncTechchaseSubpageTitle();
            if (s_activeMode == kCurModeSdi)
            {
                int cpuFt = liveCpuFtKindNow();
                if (s_net != NULL && (s_net->sdiLabelsFtKind != static_cast<s16>(cpuFt) || s_net->mainOpts[0].data == NULL))
                {
                    syncSdiRoutineOption(cpuFt);
                }
                if (s_net != NULL)
                {
                    ui::pages::ScenarioAuxMenuState* aux = ui::pages::scenarioAuxMenuState();
                    if (cpuFt >= 0 && aux->sdiMatchupPreset == 0xFFu)
                    {
                        aux->sdiMatchupPreset = sdiMatchupPresetForFighterRoutine(cpuFt, aux->sdiRoutine);
                    }
                    for (u8 i = 0u; i < kSdiMatchupPresetCount && i < s_net->auxPage.count; i++)
                    {
                        s_net->auxOpts[i].data = (aux->sdiMatchupPreset == i) ? curStr(72) : NULL;
                    }
                }
            }
#endif
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        bool curatedHideOption(u8 pageId, const ui::Option& o)
        {
            using namespace ui::pages;
            const CuratedModeDesc& d = activeDesc();
            syncDynamicScope();
            bool solo = s_scope.soloP1Values;

            // Trap 3: Keep copied Platforms choice labels/max synced after stage_options updates on frame 1.
            if (s_net != NULL && pageId == kCurPageSub && s_net->pages[P_STAGE_CAST] != NULL)
            {
                for (int si = 0; si < s_net->subPage.count; si++)
                {
                    RowRef sr = kRowPool[d.subStart + si];
                    if (sr.page == P_STAGE_CAST && sr.row == 2)
                    {
                        s_net->subOpts[si] = s_net->pages[P_STAGE_CAST]->options[2];
                        break;
                    }
                }
            }
            if (pageId == kCurPageMain)
            {
#if TM_CM_HAS_SCEN
                if (s_activeMode == kCurModeSlideOff && (o.flags & ui::kFlagScratch) != 0
                    && o.offset == kScenarioScratchOffset + offsetof(ScenarioMenuState, slideOffAttack))
                {
                    return scenarioExtMenuState()->slideOffPreset != kSlidePresetCustom;
                }
#endif
#if TM_CM_HAS_DRILLS
                if (s_activeMode == kCurModeItemTraining && (o.flags & ui::kFlagScratch) != 0
                    && o.offset == ui::kItemFuseScratchOffset)
                {
                    u8 ic = ui::pages::itemMenuState()->itemChoice;
                    if (ic == 0u)
                    {
                        game::FighterRef hRef;
                        int fk = game::findFighter(false, hRef) ? game::fighterKind(hRef.entryId, false) : -1;
                        return fk != 0x02 && fk != 0x29 && fk != 0x2E;
                    }
                    return ic != 3u && ic != 4u && ic != 5u;
                }
#endif
                return false;
            }
            if (pageId == kCurPageVisuals)
            {
#if TM_CM_HAS_DRILLS || TM_CM_HAS_CHAR
                if (solo && (o.flags & ui::kFlagScratch) != 0
                    && o.offset == ui::kDiDisplayScratchOffset
                    && (
#if TM_CM_HAS_DRILLS
                        s_activeMode == kCurModeItemTraining
#else
                        false
#endif
#if TM_CM_HAS_CHAR
                        || s_activeMode == kCurModeCharTraining
#endif
                        ))
                {
                    return true;
                }
#endif
#if TM_CM_HAS_DRILLS
                if (s_activeMode == kCurModeItemTraining && solo && (o.flags & ui::kFlagScratch) == 0
                    && o.offset == TM_FIELD(general.comboCounter))
                {
                    return true;
                }
#endif
                return false;
            }
            if (pageId == P_HUD_OVERLAYS)
            {
                if (solo && o.kind == ui::kKindMenu && o.max == P_CPU_OVERLAYS)
                {
                    return true;
                }
                if ((o.flags & ui::kFlagScratch) == 0)
                {
                    u16 off = o.offset;
                    if (off == TM_FIELD(inputViewerOpts.threatRange))
                    {
                        return true;
                    }
                    if ((d.flags & kCmAllowLedgeHud) == 0u
                        && (off == TM_FIELD(general.ledgeHud) || off == TM_FIELD(general.ledgePanel)))
                    {
                        return true;
                    }
                }
                return false;
            }
            if (pageId == P_COMBO_METERS && solo)
            {
                bool hideIntang = (d.flags & kCmAllowLedgeHud) == 0u && o.min == main::kMeterIntang;
                return (o.flags & ui::kFlagBit) != 0 && o.offset == TM_FIELD(comboTrainer.enabledMeters)
                       && (o.min == main::kMeterHitstun || o.min == main::kMeterDi || hideIntang);
            }
            if (pageId == P_P1_OVERLAYS && solo)
            {
                u16 off = o.offset;
                return (o.flags & ui::kFlagScratch) == 0
                       && (off == TM_FIELD(overlay[0].groups[game::kGroupHitstun])
                           || off == TM_FIELD(overlay[0].groups[game::kGroupShieldStun])
                           || off == TM_FIELD(overlay[0].groups[game::kGroupJumps]));
            }
            if (pageId == P_DEBUG && solo)
            {
                if (o.kind == ui::kKindMenu && o.max == P_CPU_INFO)
                {
                    return true;
                }
                if ((o.flags & ui::kFlagScratch) == 0)
                {
                    u16 off = o.offset;
                    if (off == TM_FIELD(display.grabVisualizer)
                        || off == TM_FIELD(inputViewerOpts.hitboxArrows)
                        || ((d.flags & kCmAllowLedgeHud) == 0u && off == TM_FIELD(stageOptions.ledgeGrabBox)))
                    {
                        return true;
                    }
                }
                return false;
            }
            if (pageId == P_OSD_MENU)
            {
                if (o.kind == ui::kKindMenu && o.max == P_OSD_INDIVIDUAL)
                {
                    return false;
                }
                if ((d.flags & kCmShowOsdPresets) != 0u)
                {
                    return (o.flags & ui::kFlagScratch) == 0 && o.offset == TM_FIELD(osd.suggestedOsds);
                }
                if ((o.flags & ui::kFlagScratch) != 0)
                {
                    return o.offset != ui::kOsdPosScratchOffset;
                }
                u16 off = o.offset;
                if (off == TM_FIELD(osd.suggestedOsds))
                {
                    return (d.flags & kCmShowSuggested) == 0u;
                }
                return off != TM_FIELD(osd.bgAlpha)
                       && off != TM_FIELD(osd.maxMessages)
                       && off != TM_FIELD(inputViewerOpts.autoFade)
                       && !((off == TM_FIELD(osdPresets.flags))
                            && (o.min == main::kOsdFlagMissesOnly || o.min == main::kOsdFlagFadeOverFighters
                                || o.min == main::kOsdFlagRolling || !solo));
            }
            if (pageId == P_OSD_INDIVIDUAL)
            {
                if ((o.flags & ui::kFlagScratch) != 0 || o.kind != ui::kKindToggle)
                {
                    return true;
                }
                int bit = ui::osdBitForOffset(o.offset);
                return bit < 0 || ((s_scope.allowedOsdMask & (1u << bit)) == 0u);
            }
            return false;
        }

        const char* descForRowRef(RowRef ref, const CuratedModeDesc& d)
        {
            if (ref.page == kSynthPage)
            {
                if (ref.row == kSynthCcRandomDelay)
                {
                    return curDesc(74);
                }
                if (ref.row == kSynthSubMenu)
                {
#if TM_CM_HAS_SCEN
                    if (s_activeMode == kCurModeComboLab) return curDesc(52);
                    if (s_activeMode == kCurModeTechchase)
                    {
                        return techchaseDefenseEnabled() ? curDesc(9) : curDesc(53);
                    }
                    if (s_activeMode == kCurModeSdi) return curDesc(62);
                    if (s_activeMode == kCurModeLedgetech) return curDesc(63);
                    if (s_activeMode == kCurModeSlideOff) return curDesc(65);
                    if (s_activeMode == kCurModeGrabDefense) return curDesc(64);
                    if (s_activeMode == kCurModeEdgeguard) return curDesc(27);
                    if (s_activeMode == kCurModeCc)
                    {
                        return ccPercentEnabled() ? curDesc(76) : curDesc(75);
                    }
#endif
                    return curDesc(51);
                }
                static const u8 kSynthDesc[46] = {
                    5, 6, 0xFE, 26, 27, 28, 29, 0xFD, 32, 33, 34, 35, 36, 37, 38, 44, 45, 46, 47, 48, 49, 46,
                    55, 56, 57, 58, 60, 61, 66, 67, 68, 69, 70, 71, 72, 73, 77, 78, 35, 33, 34, 79, 80, 81,
                    82, 83
                };
                if (ref.row >= 46) return NULL;
                u8 idx = kSynthDesc[ref.row];
                if (idx == 0xFE) idx = s_activeMode == kCurModeBtt ? 7 : (s_activeMode == kCurModeItemTraining ? 59 : 25);
                else if (idx == 0xFD) idx = d.resetDescIdx;
                return curDesc(idx);
            }
            return optionDesc(ref.page, ref.row);
        }

        const char* curatedOptionDesc(u8 pageId, u8 row, const ui::Option*)
        {
            const CuratedModeDesc& d = activeDesc();
            if (pageId == 0xFFu)
            {
                if (row == 0)
                {
#if TM_CM_HAS_CHAR
                    if (s_activeMode == kCurModeCharTraining && s_curCb != NULL && s_curCb->customMainDesc != NULL)
                    {
                        const char* custom = s_curCb->customMainDesc(0xFFu);
                        if (custom != NULL) return custom;
                    }
#endif
                    return curDesc(d.mainDescIdx);
                }
                if (row == 1) return curDesc((s_scope.soloP1Values || d.visualsKind == kCurVisNoDi) ? 1 : 11);
                if (row == 2) return curDesc(s_activeMode == kCurModeBtt ? 2 : 12);
                if (row == 3) return curDesc(s_activeMode == kCurModeBtt ? 3 : 13);
                int u = static_cast<int>(row) - kCurCatCount;
                if (u == 0) return curDesc(d.resetDescIdx);
                bool hasCredits = lab::creditsModalAvailable();
                if (hasCredits && u == 1) return optionDesc(ui::pages::P_COUNT, 10u);
                if ((!hasCredits && u == 1) || (hasCredits && u == 2)) return optionDesc(ui::pages::P_COUNT, 9u);
                return NULL;
            }
            if (pageId == ui::pages::P_FIGHTER_SWAP) return curDesc(d.swapWarnDescIdx);
            if (s_net == NULL) return NULL;
            if (pageId == kCurPageMain && row < s_net->mainPage.count)
            {
#if TM_CM_HAS_CHAR
                if (s_activeMode == kCurModeCharTraining)
                {
                    if (s_curCb != NULL && s_curCb->customMainDesc != NULL)
                    {
                        const char* custom = s_curCb->customMainDesc(row);
                        if (custom != NULL) return custom;
                    }
                    if (row + 3u == s_net->mainPage.count)
                    {
                        return curDesc(51); // Stage & Speed >
                    }
                    if (row + 2u == s_net->mainPage.count)
                    {
                        return curDesc(25); // Reset Rep
                    }
                    if (row + 1u == s_net->mainPage.count)
                    {
                        RowRef swapRef = {ui::pages::P_STAGE_CAST, 0};
                        return descForRowRef(swapRef, d); // Fighter Swap >
                    }
                    return NULL;
                }
#endif
                return descForRowRef(kRowPool[d.mainStart + row], d);
            }
            if (pageId == kCurPageSub && row < s_net->subPage.count) return descForRowRef(kRowPool[d.subStart + row], d);
#if TM_CM_HAS_SCEN
            if (pageId == kCurPageAux && row < s_net->auxPage.count)
            {
                if (s_activeMode == kCurModeShieldDrop && row < kSdResMoveCount) return curDesc(36);
                if (s_activeMode == kCurModeSdi && row < kSdiMatchupPresetCount) return curDesc(37);
                return NULL;
            }
#endif
            if (pageId == kCurPageVisuals && row < s_net->visCount) return descForRowRef(s_net->visSrcActive[row], d);
            if (pageId == kCurPagePrefs && row < s_net->prefCount) return descForRowRef(s_net->prefSrcActive[row], d);
            return NULL;
        }
    }

    u32 curatedMenuIsolationAllow(u8 modeId, bool freeMode)
    {
        if (modeId == kCurModeNone || modeId >= kCurModeCount)
        {
            return 0u;
        }
        const CuratedModeDesc& d = kModeDescs[modeId];
        return d.isolationAllowBase | (freeMode ? d.isolationAllowFree : 0u);
    }

    bool curatedMenuBlocksSavestates(u8 modeId)
    {
        return modeId > kCurModeNone && modeId < kCurModeCount
               && (kModeDescs[modeId].flags & kCmBlockSavestates) != 0u;
    }

    bool curatedMenuSanitizesCpuOnInit(u8 modeId)
    {
        return modeId > kCurModeNone && modeId < kCurModeCount
               && (kModeDescs[modeId].flags & kCmSanitizeCpuInit) != 0u;
    }

    bool curatedMenuAllowsOlimar(u8 modeId)
    {
        return modeId > kCurModeNone && modeId < kCurModeCount
               && (kModeDescs[modeId].isolationAllowBase & kCuratedAllowOlimar) != 0u;
    }

    u8 curatedModeForDrill(u8 drillId)
    {
        if (drillId >= 1u && drillId <= 5u) return static_cast<u8>(kCurModeLedgedash + (drillId - 1u));
        if (drillId == drills::kDrillBreakTargets) return static_cast<u8>(kCurModeBtt);
        if (drillId == drills::kDrillFootstool) return static_cast<u8>(kCurModeFootstool);
        if (drillId == drills::kDrillItemTraining) return static_cast<u8>(kCurModeItemTraining);
        if (drillId == drills::kDrillCharTraining) return static_cast<u8>(kCurModeCharTraining);
        return static_cast<u8>(kCurModeNone);
    }

    u8 curatedModeForScenario(u8 scenarioId)
    {
        static const u8 kMap[11] = {
            kCurModeNone, kCurModeComboLab, kCurModeTechchase, kCurModeEdgeguard,
            kCurModeShieldPressure, kCurModeShieldDrop, kCurModeLedgetech,
            kCurModeSlideOff, kCurModeGrabDefense, kCurModeSdi, kCurModeCc
        };
        return scenarioId <= 10u ? kMap[scenarioId] : static_cast<u8>(kCurModeNone);
    }

    bool curatedMenuInstall(u8 modeId, const CuratedModeCallbacks* callbacks)
    {
        if (modeId == kCurModeNone || modeId >= kCurModeCount)
        {
            return false;
        }
        CuratedMenuNet* net = ensureNet();
        if (net == NULL)
        {
            return false;
        }
        bool newly = (s_activeMode != modeId);
        s_activeMode = modeId;
        s_curCb = callbacks;
        const CuratedModeDesc& d = kModeDescs[modeId];

        if (ui::labMenu().pages != net->pages)
        {
            const ui::Page* const* base = ui::labMenu().pages;
            for (int i = 0; i < ui::pages::P_COUNT; i++)
            {
                net->pages[i] = base[i];
            }
            net->pages[kCurPageMain] = &net->mainPage;
            net->pages[kCurPageVisuals] = &net->visualPage;
            net->pages[kCurPagePrefs] = &net->prefPage;
            net->pages[kCurPageSub] = &net->subPage;
            net->pages[kCurPageAux] = &net->auxPage;
        }
        populateComposedPages(*net, net->pages, d);

        if (net->tabLabels[0] == NULL)
        {
            net->tabLabels[0] = curStr(d.tab0StrIdx);
        }
        net->tabLabels[1] = curStr(27);
        net->tabLabels[2] = curStr(28);
        net->tabLabels[3] = curStr(29);

        net->railUtils[0].name = curStr(d.resetLblStrIdx);
        net->railUtils[0].label = s_resetLabel;
        net->railUtils[0].onSelect = resetSettingsPressed;
        net->railUtils[1].name = curStr(30);
        net->railUtils[1].label = NULL;
        net->railUtils[1].onSelect = lab::openCreditsModal;
        net->railUtils[2].name = curStr(31);
        net->railUtils[2].label = NULL;
        net->railUtils[2].onSelect = lab::exitMatch;

        memset(&s_scope, 0, sizeof(s_scope));
        s_scope.hiddenPagesLo = d.hiddenPagesLo;
        s_scope.hiddenPagesHi = 0u;
        s_scope.hideOption = curatedHideOption;
        s_scope.zActionLabel = curStr(d.zActionStrIdx);
        s_scope.onZAction = restartFromZ;
        s_scope.optionDesc = curatedOptionDesc;
        s_scope.clearCustomConfirm = clearResetConfirm;
        s_scope.hideBrawlTraining = true;
        s_scope.hideCredits = false;
        s_scope.hideResetSettings = true;
        s_scope.directGlobalOsds = (d.flags & kCmDirectGlobalOsd) != 0u;
        syncDynamicScope();

        s_resetLabel[0] = '\0';
        ui::setLabMenuPages(net->pages, kCurPageCount);
        ui::setLabMenuLayout(kCurCatCount, kCategoryPages, net->tabLabels, kCurUtilCount, net->railUtils);
        ui::setMenuScope(&s_scope);
        return newly;
    }

    bool curatedMenuUninstall()
    {
        bool was = (s_activeMode != kCurModeNone);
        s_activeMode = kCurModeNone;
#if TM_CM_HAS_DRILLS
        s_bttCb = NULL;
#endif
        s_curCb = NULL;
        s_resetLabel[0] = '\0';
        if (ui::menuScope() == &s_scope)
        {
            ui::setMenuScope(NULL);
        }
        if (s_net != NULL && ui::labMenu().pages == s_net->pages)
        {
            ui::resetLabMenuLayout();
        }
        releaseNet();
        return was;
    }

    void curatedMenuSyncDynamic()
    {
        syncDynamicScope();
    }

    void curatedMenuSyncSdiForFighter(int cpuFtKind)
    {
        syncSdiRoutineOption(cpuFtKind);
    }

    u8 curatedMenuActiveMode()
    {
        return s_activeMode;
    }

    void bttMenuSyncState(u8 bttMode, u8 camMode)
    {
#if TM_CM_HAS_DRILLS
        u8 idx = (bttMode >= 1u && bttMode <= 3u) ? static_cast<u8>(bttMode - 1u)
                                                    : static_cast<u8>(kBttModeScratchTimed60);
        ui::menuScratch()[ui::kBttModeScratchOffset] = idx;
        ui::menuScratch()[ui::kBttCameraScratchOffset] = camMode != 0u ? 1u : 0u;
#else
        (void)bttMode;
        (void)camMode;
#endif
    }

    bool bttMenuInstall(const BttMenuCallbacks* callbacks, u8 bttMode, u8 camMode)
    {
#if TM_CM_HAS_DRILLS
        s_bttCb = callbacks;
        bttMenuSyncState(bttMode, camMode);
        bool newly = curatedMenuInstall(kCurModeBtt, NULL);
        bttMenuSyncState(bttMode, camMode);
        return newly;
#else
        (void)callbacks;
        (void)bttMode;
        (void)camMode;
        return false;
#endif
    }

    bool bttMenuUninstall()
    {
#if TM_CM_HAS_DRILLS
        return s_activeMode == kCurModeBtt ? curatedMenuUninstall() : false;
#else
        return false;
#endif
    }

    bool bttMenuInstalled()
    {
#if TM_CM_HAS_DRILLS
        return s_activeMode == kCurModeBtt;
#else
        return false;
#endif
    }

    const ui::MenuScope& curatedMenuScope()
    {
        return s_scope;
    }

    void curatedMenuClearResetConfirm()
    {
        clearResetConfirm();
    }
}
}
