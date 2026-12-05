#include "extra/btt_menu.h"

#include <cstdio>
#include <stddef.h>
#include <string.h>

#include "extra/curated_isolation_core.h"
#include "extra/menu_descriptions.h"
#include "extra/net_alloc.h"
#include "extra/scenario_presets_core.h"
#include "main/display/display.h"
#include "main/extra.h"
#include "main/game/overlays.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/lab_menu.h"
#include "main/ui/pages/scenarios.h"
#include "shared/drill_session.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kCurCatCount = 4,
            kCurUtilCount = 3,
            kCurMaxMain = 16,
            kCurMaxVis = 14,
            kCurMaxScene = 4,
            kCurMaxPref = 12,
            kCurMaxSub = 10,
            kBttModeScratchTimed60 = 1,  // 0 = Timed 30s, 1 = Timed 60s, 2 = Infinite
            kBttModeScratchInfinite = 2,
            kSynthPage = 0xFEu
        };

        enum CuratedVisualsKind {
            kCurVisSolo = 0,      // BTT, Ledgedash, Wavedash
            kCurVisDynamic = 1,   // L-Cancel, Float/DJC (switches Solo <-> 2P by Target)
            kCurVis2pNoDi = 2,    // Powershield (2P, no DI Display, no Combo Counter)
            kCurVis2pFocused = 3, // Techchase, Edgeguard (2P + DI Display, no Combo Counter)
            kCurVisSandbox = 4    // Combo Lab (2P + Combo Counter + DI + Lab Debug)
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
            kCmBlockDpadDownInSet = 1 << 8,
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
            kSynthDispPreset = 8,
            kSynthSceneMenu = 9,
            kSynthLeniency = 10,
            kSynthSdiPreset = 11,
            kSynthSdiLucasSetup = 12,
            kSynthLtMode = 13,
            kSynthLtBelowPreset = 14,
            kSynthLtSpikePreset = 15,
            kSynthSwapCpu = 16,
            kSynthSlidePreset = 17,
            kSynthCcPreset = 18,
            kSynthCcMove = 19,
            kSynthCcPercent = 20,
            kSynthGrabDiGoal = 21,
            kSynthGrabMixup = 22,
            kSynthBttTimeUp = 23
        };

        struct RowRef {
            u8 page;
            u8 row;
        };

        // 48-byte zero-relocation mode descriptor (0 pointers -> 0 R_PPC_ADDR32 relocs).
        struct CuratedModeDesc {
            u32 allowedOsdMask;
            u32 allowedOsdMaskSolo;
            u32 isolationAllowBase;
            u32 isolationAllowFree;
            u32 hiddenPagesLo;
            u32 hiddenPagesHi;
            u16 flags;
            u16 speedGateRowMask;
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
            u8 stagePlatSlot;
            u8 restartLblStrIdx;
            u8 pad[2];
        };

        TM_STATIC_ASSERT(sizeof(CuratedModeDesc) == 48, tm_curated_mode_desc_48b);

        // Single packed NUL-separated string table for tab/page/action labels (0 pointer relocs).
        static const char kCurStrings[] =
            "\0"                         // 0: empty
            "Targets\0"                  // 1
            "Break the Targets\0"        // 2
            "Reset BTT Settings\0"       // 3
            "Restart\0"                  // 4
            "Restart Run\0"              // 5
            "Ledgedash\0"                // 6
            "Reset Drill Settings\0"     // 7
            "Reset\0"                    // 8
            "Reset Ledge\0"              // 9
            "Wavedash\0"                 // 10
            "Wavedash / Waveland\0"      // 11
            "Reset / Restart\0"          // 12
            "L-Cancel\0"                 // 13
            "Float / DJC\0"              // 14
            "Float / Hover & DJC\0"      // 15
            "Powershield\0"              // 16
            "Combo\0"                    // 17
            "Combo Lab\0"                // 18
            "CPU & Lab Setup\0"          // 19
            "Reset Combo Settings\0"     // 20
            "Techchase\0"                // 21
            "Tech Options\0"             // 22
            "Reset Tech Settings\0"      // 23
            "Edgeguard\0"                // 24
            "More Setup\0"               // 25
            "Reset Edge Settings\0"      // 26
            "Visuals\0"                  // 27
            "OSDs\0"                     // 28
            "Prefs\0"                    // 29
            "Credits\0"                  // 30
            "Return to Mode Select\0"    // 31
            "Reset Now\0"                // 32
            "CPU Options\0"              // 33
            "Stage & Cast\0"             // 34
            "SDI\0"                      // 35
            "SDI Training\0"             // 36
            "Reset SDI Settings\0"       // 37
            "Ledgetech\0"                // 38
            "Ledgetech & Walltech\0"     // 39
            "Slide-Off\0"                // 40
            "CC / ASDI\0"                // 41
            "CC / ASDI-Down\0"           // 42
            "Shield Drop\0"              // 43
            "Shield / OoS\0"             // 44
            "Shield Pressure / OoS\0"    // 45
            "Grab / DI\0"                // 46
            "Grab Defense / Throw DI\0"  // 47
            "Reset Mode Settings\0"      // 48
            "Preferences\0"              // 49
            "Footstool\0"                // 50
            "Footstool & AGT\0"          // 51
            "Reset Ledge Settings\0"     // 52
            "Reset Slide Settings\0"     // 53
            "Reset CC Settings\0"        // 54
            "Reset Drop Settings\0"      // 55
            "Reset Shield Settings\0"    // 56
            "Reset Grab Settings";       // 57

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
            return nulStrAt(kCurStrings, idx);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        // Canonical page hide masks (defense-in-depth).
        static const u32 kHideLoSolo =
            (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS) | (1u << ui::pages::P_CPU)
            | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY) | (1u << ui::pages::P_STAGE_CAST)
            | (1u << ui::pages::P_CONTROLS) | (1u << ui::pages::P_DEBUG) | (1u << ui::pages::P_COMBO_TRAINER)
            | (1u << ui::pages::P_COMBO_METERS) | (1u << ui::pages::P_CPU_OVERLAYS) | (1u << ui::pages::P_CPU_INFO)
            | (1u << ui::pages::P_LEDGEDASH_HUD) | (1u << ui::pages::P_OLIMAR);

        static const u32 kHideHiSolo =
            (1u << (ui::pages::P_HUD_OVERLAYS - 32)) | (1u << (ui::pages::P_RESET_DATA - 32));

        static const u32 kHideLo2p =
            (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS) | (1u << ui::pages::P_CPU)
            | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY) | (1u << ui::pages::P_STAGE_CAST)
            | (1u << ui::pages::P_CONTROLS) | (1u << ui::pages::P_DEBUG) | (1u << ui::pages::P_COMBO_TRAINER)
            | (1u << ui::pages::P_OLIMAR);

        static const u32 kHideLoCombo =
            (1u << ui::pages::P_GENERAL) | (1u << ui::pages::P_SCENARIOS)
            | (1u << ui::pages::P_RECORDING) | (1u << ui::pages::P_DISPLAY)
            | (1u << ui::pages::P_CONTROLS);

        static const u32 kHideHiResetOnly = (1u << (ui::pages::P_RESET_DATA - 32));

        // Flat zero-relocation row pool for all 17 Curated Tab-0 & overflow Subpages.
        static const RowRef kRowPool[] = {
            // [0..11] BTT Main (12 rows; stagePlatSlot = 6, speedGateMask = bits 10,11)
            {kSynthPage, kSynthBttMode},
            {kSynthPage, kSynthBttCam},
            {kSynthPage, kSynthBttTimeUp},
            {kSynthPage, kSynthRestart},
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 6)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [12..24] Ledgedash Main (13 rows; stagePlatSlot = 7, speedGateMask = bits 11,12)
            {ui::pages::P_SCENARIOS, 44},  // Practice Mode
            {ui::pages::P_SCENARIOS, 48},  // Reset Ledge
            {ui::pages::P_SCENARIOS, 49},  // Ledge Auto-Reset
            {ui::pages::P_SCENARIOS, 50},  // Ledgegrab Limit
            {kSynthPage, kSynthRestart},   // Reset Ledge
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 7)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [25..35] Wavedash Main (11 rows; stagePlatSlot = 5, speedGateMask = bits 9,10)
            {ui::pages::P_SCENARIOS, 44},  // Practice Mode
            {ui::pages::P_SCENARIOS, 53},  // Target Zone
            {kSynthPage, kSynthRestart},   // Reset / Restart
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 5)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [36..46] L-Cancel Main (11 rows; stagePlatSlot = 5, speedGateMask = bits 9,10)
            {ui::pages::P_SCENARIOS, 44},  // Practice Mode
            {ui::pages::P_SCENARIOS, 51},  // Target
            {kSynthPage, kSynthRestart},   // Reset / Restart
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 5)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [47..56] Float / Hover & DJC Main (10 rows; stagePlatSlot = 5, speedGateMask = bits 8,9)
            {ui::pages::P_SCENARIOS, 44},  // Practice Mode
            {ui::pages::P_SCENARIOS, 52},  // Target (default Off)
            {kSynthPage, kSynthRestart},   // Reset / Restart
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap (P1 6-cast filter)
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 5)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [57..70] Powershield Main (14 rows; stagePlatSlot = 8, speedGateMask = bits 12,13)
            {ui::pages::P_SCENARIOS, 44},  // Practice Mode
            {ui::pages::P_SCENARIOS, 45},  // Attack Mode
            {ui::pages::P_SCENARIOS, 46},  // Shot Height
            {ui::pages::P_SCENARIOS, 47},  // Cadence
            {kSynthPage, kSynthPsMove},    // CPU Movement (Still / Pace)
            {kSynthPage, kSynthRestart},   // Reset / Restart
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 8)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [71..81] Combo Lab Main (11 rows; stagePlatSlot = 0xFF)
            {ui::pages::P_CPU, 0},         // CPU Damage
            {ui::pages::P_SCENARIOS, 3},   // Combo Escape
            {ui::pages::P_SCENARIOS, 4},   // Edit Air Pool (hidden unless Custom Pool)
            {ui::pages::P_SCENARIOS, 5},   // Reset Delay
            {ui::pages::P_SCENARIOS, 6},   // DI
            {ui::pages::P_SCENARIOS, 7},   // Tech Option
            {ui::pages::P_SCENARIOS, 8},   // Reset Target
            {ui::pages::P_SCENARIOS, 54},  // More Combo Options > (P_COMBO_TRAINER)
            {kSynthPage, kSynthSubMenu},   // CPU & Lab Setup >
            {ui::pages::P_SCENARIOS, 42},  // Reset Now
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >

            // [82..89] Combo Lab Subpage "CPU & Lab Setup" (8 rows)
            {ui::pages::P_SCENARIOS, 1},   // Auto-Reset
            {ui::pages::P_SCENARIOS, 2},   // Side
            {kSynthPage, kSynthLinkCpu},   // CPU Options > (P_CPU)
            {kSynthPage, kSynthLinkStageCast}, // Stage & Cast > (P_STAGE_CAST)
            {ui::pages::P_GENERAL, 6},     // Camera
            {ui::pages::P_GENERAL, 7},     // Move Staling
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [90..103] Techchase Main (14 rows; stagePlatSlot = 8)
            {ui::pages::P_SCENARIOS, 9},   // Setup
            {ui::pages::P_SCENARIOS, 10},  // Position
            {ui::pages::P_SCENARIOS, 11},  // Escape
            {ui::pages::P_SCENARIOS, 17},  // DI
            {kSynthPage, kSynthSubMenu},   // Tech Options >
            {ui::pages::P_SCENARIOS, 42},  // Reset Now
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 8)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [104..111] Techchase Subpage "Tech Options" (8 rows)
            {ui::pages::P_SCENARIOS, 1},   // Auto-Reset
            {ui::pages::P_SCENARIOS, 2},   // Side
            {ui::pages::P_SCENARIOS, 12},  // Reaction Frame
            {ui::pages::P_SCENARIOS, 13},  // Tech Invisibility
            {ui::pages::P_SCENARIOS, 14},  // Invis Delay (hidden unless Invis active)
            {ui::pages::P_SCENARIOS, 15},  // Tech Sound Cue
            {ui::pages::P_SCENARIOS, 16},  // Pre-Tech Drift
            {ui::pages::P_TECH, 8},        // Mixup Weights > (P_TECH_WEIGHTS)

            // [112..127] Edgeguard Main (16 rows; stagePlatSlot = 10)
            {ui::pages::P_SCENARIOS, 18},  // Setup
            {ui::pages::P_SCENARIOS, 19},  // Launch Strength (Launch only)
            {ui::pages::P_SCENARIOS, 20},  // Distance (Spawn only)
            {ui::pages::P_SCENARIOS, 21},  // CPU Double Jump (Spawn only)
            {ui::pages::P_SCENARIOS, 22},  // Recovery Mixup
            {ui::pages::P_SCENARIOS, 23},  // Reset On
            {ui::pages::P_SCENARIOS, 2},   // Side
            {kSynthPage, kSynthSubMenu},   // More Setup >
            {ui::pages::P_SCENARIOS, 42},  // Reset Now
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 10)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            // Note: Frame Advance lives in More Setup > so Edgeguard Main stays <= 16 rows (9-10 visible)!

            // [128..132] Edgeguard Subpage "More Setup" (5 rows)
            {ui::pages::P_CPU, 0},         // CPU Damage
            {ui::pages::P_CPU, 1},         // Lock CPU Damage
            {ui::pages::P_SCENARIOS, 1},   // Auto-Reset
            {ui::pages::P_CPU, 10},        // Ledge Option
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [133..143] SDI Training Main (11 rows; 8-9 visible -> 0 default scroll)
            {kSynthPage, kSynthSdiPreset},     // Preset
            {kSynthPage, kSynthSdiLucasSetup}, // Lucas Setup (Lucas only)
            {ui::pages::P_SCENARIOS, 41},      // Multi-Hit Move (Custom only)
            {kSynthPage, kSynthSwapCpu},       // Load Preset CPU (canonical presets only)
            {kSynthPage, kSynthLeniency},      // Leniency
            {ui::pages::P_SCENARIOS, 2},       // Side
            {kSynthPage, kSynthSubMenu},       // More Setup >
            {ui::pages::P_SCENARIOS, 42},      // Reset Now
            {ui::pages::P_STAGE_CAST, 0},      // Fighter Swap >
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 0},         // Frame Advance

            // [144..151] SDI Training Subpage "More Setup" (8 rows)
            {ui::pages::P_SCENARIOS, 1},   // Auto-Reset
            {ui::pages::P_GENERAL, 1},     // Player Damage
            {ui::pages::P_GENERAL, 2},     // Lock Player Damage
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide

            // [152..163] Ledgetech Main (12 rows; 9-10 visible -> 0 default scroll)
            {kSynthPage, kSynthLtMode},        // Mode
            {kSynthPage, kSynthLtBelowPreset}, // Preset (Below-Ledge)
            {kSynthPage, kSynthLtSpikePreset}, // Preset (Offstage Spike)
            {ui::pages::P_SCENARIOS, 32},      // CPU Edgeguard (Below-Ledge Custom only)
            {kSynthPage, kSynthSwapCpu},       // Load Preset CPU (canonical presets only)
            {ui::pages::P_SCENARIOS, 29},      // Timing
            {ui::pages::P_SCENARIOS, 30},      // Spawn Position
            {kSynthPage, kSynthLeniency},      // Leniency
            {kSynthPage, kSynthSubMenu},       // More Setup >
            {ui::pages::P_SCENARIOS, 42},      // Reset Now
            {ui::pages::P_STAGE_CAST, 0},      // Fighter Swap >
            {ui::pages::P_GENERAL, 5},         // Game Speed

            // [164..173] Ledgetech Subpage "More Setup" (10 rows)
            {ui::pages::P_SCENARIOS, 28},  // Start
            {ui::pages::P_SCENARIOS, 31},  // P1 Double Jump
            {ui::pages::P_SCENARIOS, 2},   // Side
            {ui::pages::P_SCENARIOS, 1},   // Auto-Reset
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [174..182] Slide-Off Main (9 rows; 8 visible -> 0 default scroll)
            {kSynthPage, kSynthSlidePreset},   // Preset
            {ui::pages::P_SCENARIOS, 38},      // CPU Attack (Custom only)
            {kSynthPage, kSynthSwapCpu},       // Load Preset CPU (canonical presets only)
            {ui::pages::P_SCENARIOS, 2},       // Side
            {kSynthPage, kSynthSubMenu},       // More Setup >
            {ui::pages::P_SCENARIOS, 42},      // Reset Now
            {ui::pages::P_STAGE_CAST, 0},      // Fighter Swap >
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 0},         // Frame Advance

            // [183..189] Slide-Off Subpage "More Setup" (7 rows; [184..189] shared by CC/SD/SP/Grab)
            {ui::pages::P_SCENARIOS, 37},  // P1 Start
            {ui::pages::P_SCENARIOS, 1},   // Auto-Reset
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide

            // [190..199] CC / ASDI-Down Main (10 rows; 9-10 visible -> 0 default scroll)
            {kSynthPage, kSynthCcPreset},      // Preset
            {kSynthPage, kSynthCcMove},        // CPU Move
            {kSynthPage, kSynthCcPercent},     // P1 Damage
            {kSynthPage, kSynthSwapCpu},       // Load Preset CPU
            {ui::pages::P_SCENARIOS, 2},       // Side
            {kSynthPage, kSynthSubMenu},       // More Setup >
            {ui::pages::P_SCENARIOS, 42},      // Reset Now
            {ui::pages::P_STAGE_CAST, 0},      // Fighter Swap >
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 0},         // Frame Advance

            // [200..208] Shield Drop Main (9 rows; 9 visible -> 0 default scroll)
            {ui::pages::P_SCENARIOS, 33},  // Platform
            {ui::pages::P_SCENARIOS, 34},  // CPU Attack
            {ui::pages::P_SCENARIOS, 35},  // CPU Spacing
            {ui::pages::P_SCENARIOS, 36},  // CPU Facing
            {kSynthPage, kSynthSubMenu},   // More Setup >
            {ui::pages::P_SCENARIOS, 42},  // Reset Now
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [209..218] Shield Pressure / OoS Main (10 rows; 8-9 visible -> 0 default scroll)
            {ui::pages::P_SCENARIOS, 24},  // Role
            {ui::pages::P_SCENARIOS, 25},  // CPU OoS (Offense)
            {ui::pages::P_SCENARIOS, 26},  // Edit Shield Pool (Offense + Custom Pool)
            {ui::pages::P_SCENARIOS, 27},  // CPU Attack (Defense)
            {ui::pages::P_SCENARIOS, 2},   // Side
            {kSynthPage, kSynthSubMenu},   // More Setup >
            {ui::pages::P_SCENARIOS, 42},  // Reset Now
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap >
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0},     // Frame Advance

            // [219..228] Grab Defense / Throw DI Main (10 rows; 8-10 visible -> 0 default scroll)
            {ui::pages::P_SCENARIOS, 39},      // CPU Action
            {kSynthPage, kSynthGrabDiGoal},    // DI Goal (Throw modes)
            {kSynthPage, kSynthGrabMixup},     // Throw Mixup (Throw modes)
            {ui::pages::P_SCENARIOS, 40},      // P1 Damage
            {ui::pages::P_SCENARIOS, 2},       // Side
            {kSynthPage, kSynthSubMenu},       // More Setup >
            {ui::pages::P_SCENARIOS, 42},      // Reset Now
            {ui::pages::P_STAGE_CAST, 0},      // Fighter Swap >
            {ui::pages::P_GENERAL, 5},         // Game Speed
            {ui::pages::P_GENERAL, 0},         // Frame Advance

            // [229..238] Footstool & AGT Main (10 rows; stagePlatSlot = 4, speedGateMask = bits 8,9)
            {ui::pages::P_SCENARIOS, 44},  // Practice Mode
            {kSynthPage, kSynthRestart},   // Reset / Restart
            {ui::pages::P_STAGE_CAST, 0},  // Fighter Swap
            {ui::pages::P_STAGE_CAST, 2},  // Hazards
            {ui::pages::P_STAGE_CAST, 3},  // Platforms (slot 4)
            {ui::pages::P_STAGE_CAST, 4},  // Left Platform
            {ui::pages::P_STAGE_CAST, 5},  // Right Platform
            {ui::pages::P_STAGE_CAST, 33}, // Wolf Flash Guide
            {ui::pages::P_GENERAL, 5},     // Game Speed
            {ui::pages::P_GENERAL, 0}      // Frame Advance
        };
        TM_STATIC_ASSERT(sizeof(kRowPool) / sizeof(kRowPool[0]) == 239, tm_curated_row_pool_count);

        // Shared Visuals templates (all 8-10 default visible rows -> 0 default scroll).
        static const RowRef kVisSoloSrc[11] = {
            {kSynthPage, kSynthDispPreset},
            {ui::pages::P_DISPLAY, 1},      // Input Viewer
            {ui::pages::P_DISPLAY, 2},      // Input Mapping
            {ui::pages::P_DISPLAY, 3},      // Button Labels
            {ui::pages::P_DISPLAY, 0},      // Frame Meter
            {ui::pages::P_DISPLAY, 5},      // Hitboxes
            {ui::pages::P_DISPLAY, 6},      // Hitbox Colors
            {ui::pages::P_HUD_OVERLAYS, 0}, // P1 Overlays
            {ui::pages::P_DISPLAY, 9},      // Boxes & Heatmap
            {ui::pages::P_DEBUG, 0},        // P1 Info Display
            {kSynthPage, kSynthSceneMenu}   // Scene Visibility >
        };

        static const RowRef kVisDynSrc[13] = {
            {kSynthPage, kSynthDispPreset},
            {ui::pages::P_DISPLAY, 1},      // Input Viewer
            {ui::pages::P_DISPLAY, 2},      // Input Mapping
            {ui::pages::P_DISPLAY, 3},      // Button Labels
            {ui::pages::P_DISPLAY, 0},      // Frame Meter
            {ui::pages::P_DISPLAY, 5},      // Hitboxes
            {ui::pages::P_DISPLAY, 6},      // Hitbox Colors
            {ui::pages::P_DISPLAY, 9},      // Boxes & Heatmap
            {ui::pages::P_HUD_OVERLAYS, 0}, // P1 Overlays (shown when Solo)
            {ui::pages::P_DISPLAY, 10},     // Overlays & Meters (shown when 2P)
            {ui::pages::P_DEBUG, 0},        // P1 Info Display
            {ui::pages::P_DEBUG, 1},        // CPU Info Display (shown when 2P)
            {kSynthPage, kSynthSceneMenu}   // Scene Visibility >
        };

        static const RowRef kVis2pNoDiSrc[12] = {
            {kSynthPage, kSynthDispPreset},
            {ui::pages::P_DISPLAY, 1},      // Input Viewer
            {ui::pages::P_DISPLAY, 2},      // Input Mapping
            {ui::pages::P_DISPLAY, 3},      // Button Labels
            {ui::pages::P_DISPLAY, 0},      // Frame Meter
            {ui::pages::P_DISPLAY, 5},      // Hitboxes
            {ui::pages::P_DISPLAY, 6},      // Hitbox Colors
            {ui::pages::P_DISPLAY, 9},      // Boxes & Heatmap
            {ui::pages::P_DISPLAY, 10},     // Overlays & Meters
            {ui::pages::P_DEBUG, 0},        // P1 Info Display
            {ui::pages::P_DEBUG, 1},        // CPU Info Display
            {kSynthPage, kSynthSceneMenu}   // Scene Visibility >
        };

        static const RowRef kVis2pFocusedSrc[14] = {
            {kSynthPage, kSynthDispPreset},
            {ui::pages::P_DISPLAY, 1},      // Input Viewer
            {ui::pages::P_DISPLAY, 2},      // Input Mapping
            {ui::pages::P_DISPLAY, 3},      // Button Labels
            {ui::pages::P_DISPLAY, 0},      // Frame Meter
            {ui::pages::P_DISPLAY, 5},      // Hitboxes
            {ui::pages::P_DISPLAY, 6},      // Hitbox Colors
            {ui::pages::P_DISPLAY, 7},      // DI Display
            {ui::pages::P_DISPLAY, 8},      // DI Vector
            {ui::pages::P_DISPLAY, 9},      // Boxes & Heatmap
            {ui::pages::P_DISPLAY, 10},     // Overlays & Meters
            {ui::pages::P_DEBUG, 0},        // P1 Info Display
            {ui::pages::P_DEBUG, 1},        // CPU Info Display
            {kSynthPage, kSynthSceneMenu}   // Scene Visibility >
        };

        static const RowRef kVisSandboxSrc[14] = {
            {kSynthPage, kSynthDispPreset},
            {ui::pages::P_DISPLAY, 1},      // Input Viewer
            {ui::pages::P_DISPLAY, 2},      // Input Mapping
            {ui::pages::P_DISPLAY, 3},      // Button Labels
            {ui::pages::P_DISPLAY, 0},      // Frame Meter
            {ui::pages::P_DISPLAY, 4},      // Combo Counter
            {ui::pages::P_DISPLAY, 5},      // Hitboxes
            {ui::pages::P_DISPLAY, 6},      // Hitbox Colors
            {ui::pages::P_DISPLAY, 7},      // DI Display
            {ui::pages::P_DISPLAY, 8},      // DI Vector
            {ui::pages::P_DISPLAY, 9},      // Boxes & Heatmap
            {ui::pages::P_DISPLAY, 10},     // Overlays & Meters
            {ui::pages::P_DISPLAY, 12},     // Lab Debug >
            {kSynthPage, kSynthSceneMenu}   // Scene Visibility >
        };

        static const RowRef kSceneSrc[kCurMaxScene] = {
            {ui::pages::P_DEBUG, 5}, // Fighter Models
            {ui::pages::P_DEBUG, 6}, // Stage Model
            {ui::pages::P_DEBUG, 7}, // Effects
            {ui::pages::P_DEBUG, 4}  // Match HUD
        };

        static const u32 kDrillAllowBase = kCuratedAllowStageOptions | kCuratedResetLayer2;

        static const CuratedModeDesc kModeDescs[kCurModeCount] = {
            // 0: None (unused sentinel)
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFFu, 0, {0, 0}},

            // 1: Break the Targets!
            {kBttAllowedOsdMask, kBttAllowedOsdMask, kDrillAllowBase, kCuratedAllowGameSpeed,
             kHideLoSolo, kHideHiSolo,
             kCmSoloDefault | kCmDirectGlobalOsd | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownAlways | kCmKeepDpadUp,
             (1u << 10) | (1u << 11), 0, 0,
             kCurModeBtt, kCurVisSolo, 12, 0,
             1, 2, 0, 3, 4, 0, 4, 8, 6, 5, {0, 0}},

            // 2: Ledgedash
            {kBttAllowedOsdMask, kBttAllowedOsdMask, kDrillAllowBase, kCuratedAllowGameSpeed,
             kHideLoSolo, kHideHiSolo,
             kCmSoloDefault | kCmShowSuggested | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownInSet | kCmKeepDpadUp | kCmKeepDpadDown,
             (1u << 11) | (1u << 12), 12, 0,
             kCurModeLedgedash, kCurVisSolo, 13, 0,
             6, 6, 0, 7, 8, 14, 22, 24, 7, 9, {0, 0}},

            // 3: Wavedash / Waveland
            {kBttAllowedOsdMask, kBttAllowedOsdMask, kDrillAllowBase, kCuratedAllowGameSpeed,
             kHideLoSolo, kHideHiSolo,
             kCmSoloDefault | kCmShowSuggested | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownInSet | kCmKeepDpadUp | kCmKeepDpadDown,
             (1u << 9) | (1u << 10), 25, 0,
             kCurModeWavedash, kCurVisSolo, 11, 0,
             10, 11, 0, 7, 8, 15, 22, 24, 5, 12, {0, 0}},

            // 4: L-Cancel
            {kCurOsdMaskDyn2p, kBttAllowedOsdMask, kDrillAllowBase, kCuratedAllowGameSpeed,
             kHideLo2p, kHideHiResetOnly,
             kCmDynamicSolo | kCmShowSuggested | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownInSet | kCmKeepDpadUp | kCmKeepDpadDown,
             (1u << 9) | (1u << 10), 36, 0,
             kCurModeLCancel, kCurVisDynamic, 11, 0,
             13, 13, 0, 7, 8, 16, 22, 24, 5, 12, {0, 0}},

            // 5: Float / Hover & DJC
            {kCurOsdMaskDyn2p, kBttAllowedOsdMask, kDrillAllowBase, kCuratedAllowGameSpeed,
             kHideLo2p, kHideHiResetOnly,
             kCmDynamicSolo | kCmShowSuggested | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownInSet | kCmKeepDpadUp | kCmKeepDpadDown,
             (1u << 8) | (1u << 9), 47, 0,
             kCurModeHoverFloat, kCurVisDynamic, 10, 0,
             14, 15, 0, 7, 8, 17, 22, 24, 5, 12, {0, 0}},

            // 6: Powershield
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab, kDrillAllowBase, kCuratedAllowGameSpeed,
             kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownInSet | kCmKeepDpadUp | kCmKeepDpadDown,
             (1u << 12) | (1u << 13), 57, 0,
             kCurModePowershield, kCurVis2pNoDi, 14, 0,
             16, 16, 0, 7, 8, 18, 22, 24, 8, 12, {0, 0}},

            // 7: Combo Lab
            {kCurOsdMaskAll, kCurOsdMaskAll,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions
                 | kCuratedAllowComboTrainer | kCuratedAllowCameraMode | kCuratedAllowFighterMech
                 | kCuratedResetLayer2,
             0u, kHideLoCombo, kHideHiResetOnly,
             kCmShowOsdPresets | kCmKeepDpadUp | kCmKeepDpadDown | kCmKeepSavestateDp
                 | kCmHasSub | kCmSanitizeCpuInit | kCmAllowLedgeHud | kCmIsScenario,
             0u, 71, 82,
             kCurModeComboLab, kCurVisSandbox, 11, 8,
             17, 18, 19, 20, 8, 19, 23, 24, 0xFFu, 32, {0, 0}},

            // 8: Techchase
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions
                 | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 90, 104,
             kCurModeTechchase, kCurVis2pFocused, 14, 8,
             21, 21, 22, 23, 8, 20, 23, 24, 8, 32, {0, 0}},

            // 9: Edgeguard
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions
                 | kCuratedAllowComboTrainer | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmAllowLedgeHud | kCmIsScenario,
             0u, 112, 128,
             kCurModeEdgeguard, kCurVis2pFocused, 16, 5,
             24, 24, 25, 26, 8, 21, 23, 24, 10, 32, {0, 0}},

            // 10: SDI Training
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 133, 144,
             kCurModeSdi, kCurVis2pFocused, 11, 8,
             35, 36, 25, 37, 8, 30, 23, 24, 0xFFu, 32, {0, 0}},

            // 11: Ledgetech & Walltech
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 152, 164,
             kCurModeLedgetech, kCurVis2pFocused, 12, 10,
             38, 39, 25, 52, 8, 31, 23, 24, 0xFFu, 32, {0, 0}},

            // 12: Slide-Off
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 174, 183,
             kCurModeSlideOff, kCurVis2pFocused, 9, 7,
             40, 40, 25, 53, 8, 39, 23, 24, 0xFFu, 32, {0, 0}},

            // 13: CC / ASDI-Down
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 190, 184,
             kCurModeCc, kCurVis2pFocused, 10, 6,
             41, 42, 25, 54, 8, 40, 23, 24, 0xFFu, 32, {0, 0}},

            // 14: Shield Drop
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 200, 184,
             kCurModeShieldDrop, kCurVis2pNoDi, 9, 6,
             43, 43, 25, 55, 8, 41, 23, 24, 0xFFu, 32, {0, 0}},

            // 15: Shield Pressure / OoS
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedAllowCpuOptions | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 209, 184,
             kCurModeShieldPressure, kCurVis2pNoDi, 10, 6,
             44, 45, 25, 56, 8, 42, 23, 24, 0xFFu, 32, {0, 0}},

            // 16: Grab Defense / Throw DI (kCurOsdMaskAll preserves Mash Out OSD!)
            {kCurOsdMaskAll, kCurOsdMaskAll,
             kCuratedAllowStageOptions | kCuratedAllowGameSpeed | kCuratedResetLayer2,
             0u, kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmKeepDpadUp | kCmKeepDpadDown
                 | kCmHasSub | kCmSanitizeCpuInit | kCmIsScenario,
             0u, 219, 184,
             kCurModeGrabDefense, kCurVis2pFocused, 10, 6,
             46, 47, 25, 57, 8, 43, 23, 24, 0xFFu, 32, {0, 0}},

            // 17: Footstool & AGT
            {kCurOsdMask2pNoGrab, kCurOsdMask2pNoGrab, kDrillAllowBase, kCuratedAllowGameSpeed,
             kHideLo2p, kHideHiResetOnly,
             kCmShowSuggested | kCmBlockSavestates | kCmGateSpeedByMode
                 | kCmBlockDpadDownInSet | kCmKeepDpadUp | kCmKeepDpadDown,
             (1u << 8) | (1u << 9), 229, 0,
             kCurModeFootstoolAgt, kCurVis2pNoDi, 10, 0,
             50, 51, 0, 7, 8, 50, 22, 24, 4, 12, {0, 0}}
        };

        // Dynamic runtime page/option buffers hosted in Heaps::Network on Wii
        // so extra .bss stays lean (~1.8 KiB reclaimed).
        struct CuratedMenuNet {
            const ui::Page* pages[kBttPageCount];
            ui::Option mainOpts[kCurMaxMain];
            ui::Option visOpts[kCurMaxVis];
            ui::Option sceneOpts[kCurMaxScene];
            ui::Option prefOpts[kCurMaxPref];
            ui::Option subOpts[kCurMaxSub];
            RowRef visSrcActive[kCurMaxVis];
            RowRef prefSrcActive[kCurMaxPref];
            ui::Page mainPage;
            ui::Page visualPage;
            ui::Page prefPage;
            ui::Page scenePage;
            ui::Page subPage;
            const char* tabLabels[kCurCatCount];
            ui::MenuAction railUtils[kCurUtilCount];
            u8 visCount;
            u8 prefCount;
        };

        static CuratedMenuNet* s_net = NULL;
#ifndef __MWERKS__
        static CuratedMenuNet s_hostNet;
#endif

        CuratedMenuNet* ensureNet()
        {
            if (s_net == NULL)
            {
#ifdef __MWERKS__
                s_net = allocNetArray<CuratedMenuNet>(1);
#else
                memset(&s_hostNet, 0, sizeof(s_hostNet));
                s_net = &s_hostNet;
#endif
            }
            return s_net;
        }

        void releaseNet()
        {
#ifdef __MWERKS__
            freeNetPtr(s_net);
#else
            s_net = NULL;
#endif
        }

        // Mutable runtime storage (only 1 curated mode active at a time).
        static u8 s_activeMode = kCurModeNone;
        static const BttMenuCallbacks* s_bttCb = NULL;
        static const CuratedModeCallbacks* s_curCb = NULL;
        static char s_resetLabel[12];
        static char s_swapCpuLabel[12];

        static const u8 kCategoryPages[kCurCatCount] = {
            kBttPageMain, kBttPageVisuals, ui::pages::P_OSD_MENU, kBttPagePrefs
        };
        static ui::MenuScope s_scope;

        const CuratedModeDesc& activeDesc()
        {
            return kModeDescs[s_activeMode < kCurModeCount ? s_activeMode : 0];
        }

        bool isFreeOrInfiniteMode()
        {
            if (s_activeMode == kCurModeBtt)
            {
                return ui::menuScratch()[ui::kBttModeScratchOffset] == kBttModeScratchInfinite;
            }
            if ((activeDesc().flags & kCmGateSpeedByMode) != 0u)
            {
                return ui::pages::practiceMenuState()->mode == 0u;
            }
            return true;
        }

        bool isSoloNow()
        {
            const CuratedModeDesc& d = activeDesc();
            if ((d.flags & kCmSoloDefault) != 0u)
            {
                return true;
            }
            if ((d.flags & kCmDynamicSolo) != 0u)
            {
                const ui::pages::PracticeMenuState* pm = ui::pages::practiceMenuState();
                if (s_activeMode == kCurModeLCancel)
                {
                    return pm->lcancelTarget == 0u;
                }
                if (s_activeMode == kCurModeHoverFloat)
                {
                    return pm->floatDjcTarget == 0u;
                }
            }
            return false;
        }

        bool psMoveEnabled()
        {
            return ui::pages::practiceMenuState()->psAttackMode == 0u; // Projectile only
        }

        void syncDisplayPresetScratch()
        {
            ui::menuScratch()[ui::kBttDispPresetScratchOffset] =
                curatedMatchDisplayPreset(main::settings(), isSoloNow());
        }

        void applyDisplayPreset(u8 preset, bool solo)
        {
            main::DisplaySettings& d = main::settings().display;
            u8 whoMask = solo ? static_cast<u8>(display::kWhoHuman) : static_cast<u8>(display::kWhoBoth);
            if (preset == kBttDispHitboxes)
            {
                d.hitboxes = solo ? static_cast<u8>(d.hitboxes | whoMask) : whoMask;
                d.envCollision = 0;
                d.models = solo ? static_cast<u8>(d.models & ~whoMask) : 0;
                d.stageModel = 1;
                d.effects = 0;
                d.hud = 1;
            }
            else if (preset == kBttDispEnvironment)
            {
                d.hitboxes = solo ? static_cast<u8>(d.hitboxes & ~whoMask) : 0;
                d.envCollision = 1;
                d.models = solo ? static_cast<u8>(d.models | whoMask) : whoMask;
                d.stageModel = 0;
                d.effects = 0;
                d.hud = 1;
            }
            else
            {
                d.hitboxes = solo ? static_cast<u8>(d.hitboxes & ~whoMask) : 0;
                d.envCollision = 0;
                d.models = solo ? static_cast<u8>(d.models | whoMask) : whoMask;
                d.stageModel = 1;
                d.effects = 1;
                d.hud = 1;
            }
        }

        void displayPresetChanged()
        {
            bool solo = isSoloNow();
            u8 v = ui::menuScratch()[ui::kBttDispPresetScratchOffset];
            if (v >= kBttDispCustom)
            {
                if (curatedMatchDisplayPreset(main::settings(), solo) == kBttDispCustom)
                {
                    return;
                }
                v = kBttDispDefault;
            }
            applyDisplayPreset(v, solo);
            ui::menuScratch()[ui::kBttDispPresetScratchOffset] = v;
        }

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

        bool sdiLucasSetupEnabled()
        {
            return ui::pages::scenarioExtMenuState()->sdiPreset == kSdiPresetLucasUsmash;
        }

        bool ltModeBelowEnabled()
        {
            return ui::pages::scenarioExtMenuState()->ledgetechMode == kLtModeBelowLedge;
        }

        bool ltModeSpikeEnabled()
        {
            return ui::pages::scenarioExtMenuState()->ledgetechMode == kLtModeOffstageSpike;
        }

        bool grabThrowModeEnabled()
        {
            u8 a = ui::pages::scenarioMenuState()->grabAction;
            return a >= kGrabActRandThrow && a <= kGrabActDThrow;
        }

        void scenarioExtChanged()
        {
            main::extraScenarioCall(main::kScenarioChanged);
            syncSwapCpuLabel();
        }

        void ltModeChanged()
        {
            ui::pages::scenarioExtMenuState()->ledgetechPreset = 0;
            main::extraScenarioCall(main::kScenarioChanged);
            syncSwapCpuLabel();
        }

        void swapCanonicalCpuPressed()
        {
            main::extraScenarioCall(main::kScenarioSwapCanonicalCpu);
        }

        void invokeRestart()
        {
            if (s_activeMode == kCurModeBtt)
            {
                if (s_bttCb != NULL && s_bttCb->onRestartRun != NULL)
                {
                    s_bttCb->onRestartRun();
                }
            }
            else if (s_curCb != NULL && s_curCb->onRestartRun != NULL)
            {
                s_curCb->onRestartRun();
            }
            else if ((activeDesc().flags & kCmIsScenario) != 0u)
            {
                main::extraScenarioCall(main::kScenarioResetNow);
            }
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
            if (s_activeMode == kCurModeBtt)
            {
                if (s_bttCb != NULL && s_bttCb->onResetSettings != NULL)
                {
                    s_bttCb->onResetSettings();
                }
            }
            else if (s_curCb != NULL && s_curCb->onResetSettings != NULL)
            {
                s_curCb->onResetSettings();
            }
        }

        TM_LABELS_BEGIN(kSynthChoiceBlob)
            TM_L("Timed 30s") TM_L("Timed 60s") TM_L("Infinite")
            TM_L("Targets") TM_L("Follow P1")
            TM_L("Still") TM_L("Pace")
            TM_L("Default") TM_L("Hitboxes") TM_L("Environment") TM_L("Custom")
            TM_L("Strict") TM_L("Normal") TM_L("Forgiving")
            TM_L("Fox U-Throw") TM_L("Lucas U-Smash") TM_L("Squirtle U-Sm")
            TM_L("Sonic U-Smash") TM_L("Fox Drill") TM_L("Custom")
            TM_L("Direct") TM_L("D-Air Confirm")
            TM_L("Below-Ledge") TM_L("Offstage Spike")
            TM_L("Marth F-Smash") TM_L("Marth D-Tilt") TM_L("Roy F-Smash")
            TM_L("Falco D-Smash") TM_L("Custom")
            TM_L("Falco D-Air") TM_L("DK D-Air") TM_L("Ganon D-Air") TM_L("Custom")
            TM_L("Marth U-Air") TM_L("Roy U-Air") TM_L("Fox U-Air") TM_L("Custom")
            TM_L("Fox") TM_L("Marth") TM_L("Sheik") TM_L("Custom")
            TM_L("Primary") TM_L("Secondary") TM_L("Mix")
            TM_L("0%") TM_L("15%") TM_L("30%") TM_L("Current")
            TM_L("Auto") TM_L("Survival") TM_L("Away") TM_L("In")
            TM_L("Instant") TM_L("Pummel") TM_L("Hold") TM_L("Random")
            TM_L("Results & Retry") TM_L("Mode Select")
        TM_LABELS_END
        TM_LABELS_ASSERT(kSynthChoiceBlob, 58, tm_synth_choice_blob_count);

        ui::Option buildSynthOption(u8 synthId, const CuratedModeDesc& d)
        {
            static const char kSynthNames[] =
                "Mode\0Camera\0CPU Movement\0Display Preset\0Leniency\0Preset\0Lucas Setup\0"
                "CPU Move\0P1 Damage\0DI Goal\0Throw Mixup\0Scene Visibility\0Load Preset CPU\0On Time Up";
            struct ChoiceDesc {
                u8 synthId, flags, off, count, def, nameIdx, cbIdx, enIdx, lblIdx;
            };
            static const u8 kExt = ui::pages::kScenarioExtScratchOffset;
            static const ChoiceDesc kChoices[17] = {
                {kSynthBttMode, ui::kFlagScratch, ui::kBttModeScratchOffset, 3, kBttModeScratchTimed60, 0, 1, 0, 0},
                {kSynthBttCam, ui::kFlagScratch, ui::kBttCameraScratchOffset, 2, 0, 1, 2, 0, 3},
                {kSynthBttTimeUp, ui::kFlagScratch, ui::kBttTimeUpActionScratchOffset, 2, 0, 13, 0, 0, 56},
                {kSynthPsMove, ui::kFlagScratch | ui::kFlagHideWhenDisabled, ui::kPsMoveScratchOffset, 2, 0, 2, 3, 1, 5},
                {kSynthDispPreset, ui::kFlagScratch, ui::kBttDispPresetScratchOffset, kBttDispPresetCount, kBttDispDefault, 3, 4, 0, 7},
                {kSynthLeniency, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, leniency), 3, 1, 4, 5, 0, 11},
                {kSynthSdiPreset, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, sdiPreset), kSdiPresetCount, 0, 5, 5, 0, 14},
                {kSynthSdiLucasSetup, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, sdiLucasSetup), kSdiLucasSetupCount, 0, 6, 5, 2, 20},
                {kSynthLtMode, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, ledgetechMode), kLtModeCount, 0, 0, 6, 0, 22},
                {kSynthLtBelowPreset, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, ledgetechPreset), kLtBelowCount, 0, 5, 5, 3, 24},
                {kSynthLtSpikePreset, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, ledgetechPreset), kLtSpikeCount, 0, 5, 5, 4, 29},
                {kSynthSlidePreset, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, slideOffPreset), kSlidePresetCount, 0, 5, 5, 0, 33},
                {kSynthCcPreset, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, ccPreset), kCcPresetCount, 0, 5, 5, 0, 37},
                {kSynthCcMove, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, ccMove), kCcMoveCount, 0, 7, 5, 0, 41},
                {kSynthCcPercent, ui::kFlagScratch, kExt + offsetof(ui::pages::ScenarioExtMenuState, ccPercent), kCcPctCount, 1, 8, 5, 0, 44},
                {kSynthGrabDiGoal, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, grabDiGoal), kGrabDiGoalCount, 0, 9, 5, 5, 48},
                {kSynthGrabMixup, ui::kFlagScratch | ui::kFlagHideWhenDisabled, kExt + offsetof(ui::pages::ScenarioExtMenuState, grabMixup), kGrabMixCount, 0, 10, 5, 5, 52}
            };
            static void (*const kCbs[7])() = {
                NULL, bttModeChanged, bttCameraChanged, psMoveChanged, displayPresetChanged, scenarioExtChanged, ltModeChanged
            };
            static bool (*const kEns[6])() = {
                NULL, psMoveEnabled, sdiLucasSetupEnabled, ltModeBelowEnabled, ltModeSpikeEnabled, grabThrowModeEnabled
            };
            ui::Option o;
            memset(&o, 0, sizeof(o));
            for (int i = 0; i < 17; i++)
            {
                if (kChoices[i].synthId == synthId)
                {
                    o.kind = ui::kKindChoice;
                    o.flags = kChoices[i].flags;
                    o.offset = kChoices[i].off;
                    o.min = TM_CHOICE_LO;
                    o.max = static_cast<s16>(kChoices[i].count - 1);
                    o.def = kChoices[i].def;
                    o.name = nulStrAt(kSynthNames, kChoices[i].nameIdx);
#ifdef __MWERKS__
                    o.data = nulStrAt(kSynthChoiceBlob, kChoices[i].lblIdx);
#else
                    o.data = &kSynthChoiceBlob[kChoices[i].lblIdx];
#endif
                    o.onChange = kCbs[kChoices[i].cbIdx];
                    o.enabled = kEns[kChoices[i].enIdx];
                    return o;
                }
            }
            switch (synthId)
            {
            case kSynthSceneMenu:
                o.kind = ui::kKindMenu;
                o.max = kBttPageScene;
                o.name = nulStrAt(kSynthNames, 11);
                break;
            case kSynthSwapCpu:
                o.kind = ui::kKindFunc;
                o.flags = ui::kFlagHideWhenDisabled;
                o.name = nulStrAt(kSynthNames, 12);
                o.data = s_swapCpuLabel;
                o.onChange = swapCanonicalCpuPressed;
                o.enabled = swapCpuEnabled;
                break;
            case kSynthRestart:
                o.kind = ui::kKindFunc;
                o.name = curStr(d.restartLblStrIdx);
                o.onChange = restartFromRow;
                break;
            case kSynthSubMenu:
                o.kind = ui::kKindMenu;
                o.max = kCurPageSub;
                o.name = curStr(d.subTitleStrIdx);
                break;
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
            case kSynthResetMode:
                o.kind = ui::kKindFunc;
                o.flags = ui::kFlagTabsOnly;
                o.name = curStr(d.resetLblStrIdx);
                o.data = s_resetLabel;
                o.onChange = resetSettingsPressed;
                break;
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
            // 1. Tab 0 Main page
            int mCnt = d.mainCount <= kCurMaxMain ? d.mainCount : kCurMaxMain;
            for (int i = 0; i < mCnt; i++)
            {
                RowRef rr = kRowPool[d.mainStart + i];
                ui::Option o = resolveRowRef(base, rr, d);
                if ((d.speedGateRowMask & (1u << i)) != 0u)
                {
                    o.flags &= static_cast<u8>(~ui::kFlagHideWhenDisabled);
                    o.enabled = isFreeOrInfiniteMode;
                }
                net.mainOpts[i] = o;
            }
            net.mainPage.title = curStr(d.titleStrIdx);
            net.mainPage.options = net.mainOpts;
            net.mainPage.count = static_cast<u8>(mCnt);

            // 2. Optional overflow Subpage (Combo Lab, Techchase, Edgeguard, Scenarios)
            int sCnt = d.subCount <= kCurMaxSub ? d.subCount : kCurMaxSub;
            for (int i = 0; i < sCnt; i++)
            {
                net.subOpts[i] = resolveRowRef(base, kRowPool[d.subStart + i], d);
            }
            net.subPage.title = curStr(d.subTitleStrIdx);
            net.subPage.options = net.subOpts;
            net.subPage.count = static_cast<u8>(sCnt);

            // 3. Tab 1 Visuals page
            const RowRef* vSrc = kVisSoloSrc;
            int vCnt = 11;
            switch (d.visualsKind)
            {
            case kCurVisDynamic:
                vSrc = kVisDynSrc;
                vCnt = 13;
                break;
            case kCurVis2pNoDi:
                vSrc = kVis2pNoDiSrc;
                vCnt = 12;
                break;
            case kCurVis2pFocused:
                vSrc = kVis2pFocusedSrc;
                vCnt = 14;
                break;
            case kCurVisSandbox:
                vSrc = kVisSandboxSrc;
                vCnt = 14;
                break;
            default:
                break;
            }
            net.visCount = static_cast<u8>(vCnt);
            for (int i = 0; i < vCnt; i++)
            {
                net.visSrcActive[i] = vSrc[i];
                ui::Option o = resolveRowRef(base, vSrc[i], d);
                if (vSrc[i].page == ui::pages::P_DISPLAY && vSrc[i].row == 5) // Hitboxes
                {
                    o.onChange = syncDisplayPresetScratch;
                }
                net.visOpts[i] = o;
            }
            net.visualPage.title = curStr(27);
            net.visualPage.options = net.visOpts;
            net.visualPage.count = net.visCount;

            // 4. Visuals > Scene Visibility subpage
            for (int i = 0; i < kCurMaxScene; i++)
            {
                ui::Option o = base[kSceneSrc[i].page]->options[kSceneSrc[i].row];
                o.onChange = syncDisplayPresetScratch;
                net.sceneOpts[i] = o;
            }
            net.scenePage.title = buildSynthOption(kSynthSceneMenu, d).name;
            net.scenePage.options = net.sceneOpts;
            net.scenePage.count = kCurMaxScene;

            // 5. Tab 3 Prefs page (dynamically composed from descriptor flags)
            int pCnt = 0;
            bool gated = (d.flags & kCmGateSpeedByMode) != 0u;
            const RowRef kFixedHead[2] = {{ui::pages::P_DISPLAY, 11}, {ui::pages::P_CONTROLS, 8}};
            for (int i = 0; i < 2; i++)
            {
                net.prefSrcActive[pCnt] = kFixedHead[i];
                net.prefOpts[pCnt] = base[kFixedHead[i].page]->options[kFixedHead[i].row];
                pCnt++;
            }
            if ((d.flags & kCmKeepDpadUp) != 0u)
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = 3;
                net.prefOpts[pCnt] = base[ui::pages::P_CONTROLS]->options[3];
                pCnt++;
            }
            if ((d.flags & kCmKeepDpadDown) != 0u)
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = 4;
                ui::Option o = base[ui::pages::P_CONTROLS]->options[4];
                if (gated)
                {
                    o.flags |= ui::kFlagHideWhenDisabled;
                    o.enabled = isFreeOrInfiniteMode;
                }
                net.prefOpts[pCnt] = o;
                pCnt++;
            }
            if ((d.flags & kCmKeepSavestateDp) != 0u)
            {
                for (u8 r = 5; r <= 6; r++)
                {
                    net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                    net.prefSrcActive[pCnt].row = r;
                    net.prefOpts[pCnt] = base[ui::pages::P_CONTROLS]->options[r];
                    pCnt++;
                }
            }
            // Frame Advance controls: Advance Button (0), Hold Repeat Delay (1), optional Rewind (2 on Combo Lab).
            for (u8 r = 0; r <= 1; r++)
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = r;
                ui::Option o = base[ui::pages::P_CONTROLS]->options[r];
                if (gated)
                {
                    o.flags |= ui::kFlagHideWhenDisabled;
                    o.enabled = isFreeOrInfiniteMode;
                }
                net.prefOpts[pCnt] = o;
                pCnt++;
            }
            if ((d.flags & kCmKeepSavestateDp) != 0u)
            {
                net.prefSrcActive[pCnt].page = ui::pages::P_CONTROLS;
                net.prefSrcActive[pCnt].row = 2; // Rewind Button (Combo Lab)
                net.prefOpts[pCnt] = base[ui::pages::P_CONTROLS]->options[2];
                pCnt++;
            }
            // Top-Tabs parity utility rows: Reset <Mode> Settings, Credits, Return to Mode Select.
            net.prefSrcActive[pCnt].page = kSynthPage;
            net.prefSrcActive[pCnt].row = kSynthResetMode;
            net.prefOpts[pCnt] = buildSynthOption(kSynthResetMode, d);
            pCnt++;

            net.prefSrcActive[pCnt].page = ui::pages::P_GENERAL;
            net.prefSrcActive[pCnt].row = 11; // Credits
            net.prefOpts[pCnt] = base[ui::pages::P_GENERAL]->options[11];
            pCnt++;

            net.prefSrcActive[pCnt].page = ui::pages::P_GENERAL;
            net.prefSrcActive[pCnt].row = 12; // Return to Mode Select
            net.prefOpts[pCnt] = base[ui::pages::P_GENERAL]->options[12];
            pCnt++;

            net.prefCount = static_cast<u8>(pCnt);
            net.prefPage.title = curStr(49);
            net.prefPage.options = net.prefOpts;
            net.prefPage.count = net.prefCount;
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
            if ((d.flags & kCmBlockDpadDownAlways) != 0u)
            {
                s_scope.blockDpadDownFa = true;
            }
            else if ((d.flags & kCmBlockDpadDownInSet) != 0u)
            {
                s_scope.blockDpadDownFa = !isFreeOrInfiniteMode();
            }
            else
            {
                s_scope.blockDpadDownFa = false;
            }
            syncDisplayPresetScratch();
            syncSwapCpuLabel();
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
            if (s_net != NULL && pageId == kBttPageMain && d.stagePlatSlot != 0xFFu
                && d.stagePlatSlot < s_net->mainPage.count && s_net->pages[P_STAGE_CAST] != NULL)
            {
                s_net->mainOpts[d.stagePlatSlot] = s_net->pages[P_STAGE_CAST]->options[3];
            }
            if (s_net != NULL && pageId == kCurPageSub && s_net->pages[P_STAGE_CAST] != NULL)
            {
                for (int si = 0; si < s_net->subPage.count; si++)
                {
                    RowRef sr = kRowPool[d.subStart + si];
                    if (sr.page == P_STAGE_CAST && sr.row == 3)
                    {
                        s_net->subOpts[si] = s_net->pages[P_STAGE_CAST]->options[3];
                        break;
                    }
                }
            }
            if (pageId == kBttPageMain)
            {
                if (s_activeMode == kCurModeSdi && (o.flags & ui::kFlagScratch) != 0
                    && o.offset == kScenarioScratchOffset + offsetof(ScenarioMenuState, multiHitMove))
                {
                    return scenarioExtMenuState()->sdiPreset != kSdiPresetCustom;
                }
                if (s_activeMode == kCurModeLedgetech && (o.flags & ui::kFlagScratch) != 0
                    && o.offset == kScenarioScratchOffset + offsetof(ScenarioMenuState, ledgetechAttack))
                {
                    const ScenarioExtMenuState* ext = scenarioExtMenuState();
                    return !(ext->ledgetechMode == kLtModeBelowLedge && ext->ledgetechPreset == kLtBelowCustom);
                }
                if (s_activeMode == kCurModeSlideOff && (o.flags & ui::kFlagScratch) != 0
                    && o.offset == kScenarioScratchOffset + offsetof(ScenarioMenuState, slideOffAttack))
                {
                    return scenarioExtMenuState()->slideOffPreset != kSlidePresetCustom;
                }
                return false;
            }
            if (pageId == kBttPageVisuals)
            {
                if ((o.flags & ui::kFlagScratch) != 0 && o.offset == ui::kBttDispPresetScratchOffset)
                {
                    return false;
                }
                if (d.visualsKind == kCurVisDynamic)
                {
                    if (o.kind == ui::kKindMenu && o.max == P_HMN_OVERLAYS) return !solo;
                    if (o.kind == ui::kKindMenu && o.max == P_HUD_OVERLAYS) return solo;
                    if (o.kind == ui::kKindMenu && o.max == P_CPU_INFO) return solo;
                }
                return false;
            }
            if (pageId == P_HUD_OVERLAYS)
            {
                if ((o.flags & ui::kFlagScratch) == 0 && o.offset == TM_FIELD(general.offlineVersus))
                {
                    return true;
                }
                if (o.kind == ui::kKindMenu && o.max == P_LEDGEDASH_HUD && (d.flags & kCmAllowLedgeHud) == 0u)
                {
                    return true;
                }
                return false;
            }
            if (pageId == P_DEBUG)
            {
                // Combo Lab exposes P_DEBUG under Visuals; hide Scene Visibility rows already in Scene Visibility >.
                if ((o.flags & ui::kFlagScratch) == 0)
                {
                    u16 off = o.offset;
                    if (off == TM_FIELD(display.hud) || off == TM_FIELD(display.models)
                        || off == TM_FIELD(display.stageModel) || off == TM_FIELD(display.effects))
                    {
                        return true;
                    }
                }
                return false;
            }
            if (pageId == P_HMN_OVERLAYS && solo)
            {
                u16 off = o.offset;
                return (o.flags & ui::kFlagScratch) == 0
                       && (off == TM_FIELD(overlay[0].groups[game::kGroupHitstun])
                           || off == TM_FIELD(overlay[0].groups[game::kGroupShieldStun])
                           || off == TM_FIELD(overlay[0].groups[game::kGroupJumps]));
            }
            if (pageId == P_COLLISION && solo)
            {
                return (o.flags & ui::kFlagScratch) == 0 && o.offset == TM_FIELD(display.grabVisualizer);
            }
            if (pageId == P_OSD_MENU)
            {
                if (o.kind == ui::kKindMenu && o.max == P_OSD_INDIVIDUAL)
                {
                    return false;
                }
                if ((d.flags & kCmShowOsdPresets) != 0u)
                {
                    // Combo Lab keeps OSD Preset / Save Target / Save Current OSDs; hides Suggested OSDs (none).
                    return (o.flags & ui::kFlagScratch) == 0 && o.offset == TM_FIELD(osd.suggestedOsds);
                }
                if ((o.flags & ui::kFlagScratch) != 0)
                {
                    return true;
                }
                u16 off = o.offset;
                if (off == TM_FIELD(osd.suggestedOsds))
                {
                    return (d.flags & kCmShowSuggested) == 0u;
                }
                return off != TM_FIELD(osd.position)
                       && off != TM_FIELD(osd.maxMessages)
                       && off != TM_FIELD(osd.timingMeter)
                       && off != TM_FIELD(osd.techSparkle)
                       && off != TM_FIELD(osdPresets.techSparkleStyle);
            }
            if (pageId == P_OSD_INDIVIDUAL)
            {
                if ((o.flags & ui::kFlagScratch) != 0)
                {
                    return true;
                }
                // Trap 4: Allow Advantage Tolerance (kKindInt) whenever Shield/Hit Advantage OSD is allowed.
                if (o.kind == ui::kKindInt && o.offset == TM_FIELD(osd.advantageTolerance))
                {
                    return (s_scope.allowedOsdMask & (ui::kSugFrameAdvantage | ui::kSugFrameAdvantageHit)) == 0u;
                }
                if (o.kind != ui::kKindToggle)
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
                if (ref.row == kSynthBttTimeUp)
                {
                    return "After TIME!: show quick Results & Retry card or return to Mode Select.";
                }
                static const u8 kSynthDesc[23] = {
                    5, 6, 0xFE, 26, 27, 28, 29, 0xFD, 9, 10, 32, 33, 34, 35, 36, 37, 38, 44, 45, 46, 47, 48, 49
                };
                if (ref.row >= 23) return NULL;
                u8 idx = kSynthDesc[ref.row];
                if (idx == 0xFE) idx = s_activeMode == kCurModeBtt ? 7 : 25;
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
                if (row == 0) return curDesc(d.mainDescIdx);
                if (row == 1) return curDesc(s_scope.soloP1Values ? 1 : 11);
                if (row == 2) return curDesc((d.flags & kCmDirectGlobalOsd) != 0u ? 2 : 12);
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
            if (pageId == kBttPageMain && row < s_net->mainPage.count) return descForRowRef(kRowPool[d.mainStart + row], d);
            if (pageId == kCurPageSub && row < s_net->subPage.count) return descForRowRef(kRowPool[d.subStart + row], d);
            if (pageId == kBttPageVisuals && row < s_net->visCount) return descForRowRef(s_net->visSrcActive[row], d);
            if (pageId == kBttPageScene && row < kCurMaxScene) return optionDesc(kSceneSrc[row].page, kSceneSrc[row].row);
            if (pageId == kBttPagePrefs && row < s_net->prefCount) return descForRowRef(s_net->prefSrcActive[row], d);
            return NULL;
        }

        void curatedOnPageReset(u8 pageId)
        {
            if (pageId == kBttPageVisuals || pageId == kBttPageScene)
            {
                syncDisplayPresetScratch();
            }
            else if (pageId == kBttPageMain && (activeDesc().flags & kCmIsScenario) != 0u
                     && ui::pages::scenarioMenuState()->preset != ui::pages::kPresetOff)
            {
                main::extraScenarioCall(main::kScenarioResetScenarioSettings);
            }
            syncDynamicScope();
        }

        static bool s_guardActive = false;
        static bool s_guardHidePreset = false;

        bool guardHideOption(u8 pageId, const ui::Option& o)
        {
            if (pageId == ui::pages::P_SCENARIOS)
            {
                if (s_guardHidePreset && (o.flags & ui::kFlagScratch) != 0
                    && o.offset == ui::pages::kScenarioScratchOffset)
                {
                    return true;
                }
                if (o.kind == ui::kKindFunc && o.name != NULL
                    && o.name[0] == 'E' && o.name[1] == 'x')
                {
                    return true;
                }
            }
            return false;
        }

        void guardOnPageReset(u8 pageId)
        {
            if (pageId == ui::pages::P_SCENARIOS
                && ui::pages::scenarioMenuState()->preset != ui::pages::kPresetOff)
            {
                main::extraScenarioCall(main::kScenarioResetScenarioSettings);
            }
        }

        static ui::MenuScope s_guardScope = {
            0u,
            (1u << (ui::pages::P_RESET_DATA - 32)),
            guardHideOption,
            0u,
            NULL,
            NULL,
            NULL,
            NULL,
            guardOnPageReset,
            false,
            true,
            false,
            true,
            false,
            true
        };

        void clearGuardIfOwned()
        {
            s_guardActive = false;
            s_guardHidePreset = false;
            if (ui::menuScope() == &s_guardScope)
            {
                ui::setMenuScope(NULL);
            }
        }
    }

    u8 curatedMatchDisplayPreset(const main::Settings& s, bool solo)
    {
        bool hb = solo ? ((s.display.hitboxes & display::kWhoHuman) != 0) : (s.display.hitboxes == display::kWhoBoth);
        bool hbOff = solo ? ((s.display.hitboxes & display::kWhoHuman) == 0) : (s.display.hitboxes == 0);
        bool env = s.display.envCollision != 0;
        bool mdl = solo ? ((s.display.models & display::kWhoHuman) != 0) : (s.display.models == display::kWhoBoth);
        bool mdlOff = solo ? ((s.display.models & display::kWhoHuman) == 0) : (s.display.models == 0);
        bool stg = s.display.stageModel != 0;
        bool fx = s.display.effects != 0;
        bool hud = s.display.hud != 0;
        if (hbOff && !env && mdl && stg && fx && hud)
        {
            return static_cast<u8>(kBttDispDefault);
        }
        if (hb && !env && mdlOff && stg && !fx && hud)
        {
            return static_cast<u8>(kBttDispHitboxes);
        }
        if (hbOff && env && mdl && !stg && !fx && hud)
        {
            return static_cast<u8>(kBttDispEnvironment);
        }
        return static_cast<u8>(kBttDispCustom);
    }

    u8 bttMatchDisplayPreset(const main::Settings& s)
    {
        return curatedMatchDisplayPreset(s, true);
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

    u8 curatedModeForDrill(u8 drillId)
    {
        if (drillId >= 1u && drillId <= 5u) return static_cast<u8>(kCurModeLedgedash + (drillId - 1u));
        if (drillId == drills::kDrillComboBreakRush) return static_cast<u8>(kCurModeBtt);
        if (drillId == drills::kDrillFootstoolAgt) return static_cast<u8>(kCurModeFootstoolAgt);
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
            net->pages[kBttPageMain] = &net->mainPage;
            net->pages[kBttPageVisuals] = &net->visualPage;
            net->pages[kBttPagePrefs] = &net->prefPage;
            net->pages[kBttPageScene] = &net->scenePage;
            net->pages[kCurPageSub] = &net->subPage;
        }
        populateComposedPages(*net, net->pages, d);

        net->tabLabels[0] = curStr(d.tab0StrIdx);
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
        s_scope.hiddenPagesHi = d.hiddenPagesHi;
        s_scope.hideOption = curatedHideOption;
        s_scope.zActionLabel = curStr(d.zActionStrIdx);
        s_scope.onZAction = restartFromZ;
        s_scope.optionDesc = curatedOptionDesc;
        s_scope.clearCustomConfirm = clearResetConfirm;
        s_scope.onPageReset = curatedOnPageReset;
        s_scope.hideBrawlTraining = true;
        s_scope.hideCredits = false;
        s_scope.hideResetSettings = true;
        s_scope.directGlobalOsds = (d.flags & kCmDirectGlobalOsd) != 0u;
        syncDynamicScope();

        s_guardActive = false;
        s_guardHidePreset = false;
        s_resetLabel[0] = '\0';
        ui::setLabMenuPages(net->pages, kBttPageCount);
        ui::setLabMenuLayout(kCurCatCount, kCategoryPages, net->tabLabels, kCurUtilCount, net->railUtils);
        ui::setMenuScope(&s_scope);
        return newly;
    }

    bool curatedMenuUninstall()
    {
        bool was = (s_activeMode != kCurModeNone);
        s_activeMode = kCurModeNone;
        s_bttCb = NULL;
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

    u8 curatedMenuActiveMode()
    {
        return s_activeMode;
    }

    void bttMenuSyncState(u8 rushMode, u8 camMode)
    {
        u8 idx = (rushMode >= 1u && rushMode <= 3u) ? static_cast<u8>(rushMode - 1u)
                                                    : static_cast<u8>(kBttModeScratchTimed60);
        ui::menuScratch()[ui::kBttModeScratchOffset] = idx;
        ui::menuScratch()[ui::kBttCameraScratchOffset] = camMode != 0u ? 1u : 0u;
        syncDisplayPresetScratch();
    }

    bool bttMenuInstall(const BttMenuCallbacks* callbacks, u8 rushMode, u8 camMode)
    {
        s_bttCb = callbacks;
        bttMenuSyncState(rushMode, camMode);
        bool newly = curatedMenuInstall(kCurModeBtt, NULL);
        bttMenuSyncState(rushMode, camMode);
        return newly;
    }

    bool bttMenuUninstall()
    {
        return s_activeMode == kCurModeBtt ? curatedMenuUninstall() : false;
    }

    bool bttMenuInstalled()
    {
        return s_activeMode == kCurModeBtt;
    }

    const ui::MenuScope& bttMenuScope()
    {
        return s_scope;
    }

    void bttMenuClearResetConfirm()
    {
        clearResetConfirm();
    }

    void curatedGuardSet(bool active, bool hidePresetRow, bool blockDpadDownFa)
    {
        if (s_activeMode != kCurModeNone)
        {
            return;
        }
        if (!active)
        {
            clearGuardIfOwned();
            return;
        }
        s_guardActive = true;
        s_guardHidePreset = hidePresetRow;
        s_guardScope.blockDpadDownFa = blockDpadDownFa;
        ui::setMenuScope(&s_guardScope);
    }

    bool curatedGuardActive()
    {
        return s_guardActive && ui::menuScope() == &s_guardScope;
    }
}
}
