#pragma once

#include <stddef.h>
#include <types.h>

#include "main/cpu/cpu_settings.h"
#include "shared/block_layout.h"
#include "shared/interface.h"
#include "shared/version.h"

// Every lab setting, in one plain struct kept in the stub's settings block
// so it survives the match module's unloading between matches. Only bytes
// and big-endian halfwords, so it can be written to the SD card as it is;
// a new layout bumps kSettingsVersion and old blocks are reset to defaults.
//
// One struct per feature area, each with its own reserved bytes: an area's
// new settings go into its reserved space (shrunk by the size added), so no
// other area's fields move. Defaults of fields a menu row shows come from
// that row (ui/pages/pages.h); resetSettings() sets the rest.
namespace tm {
namespace main {
    enum {
        kSettingsMagic = 0x544D5354, // "TMST"
        kSettingsVersion = 2,
        kInfoRows = 8
    };

    // Who a per-fighter block describes: the human player or the CPU.
    enum Side {
        kSideHuman = 0,
        kSideCpu = 1,
        kSideCount = 2
    };

    // Controls > Frame Advance Button.
    enum AdvanceButton {
        kAdvanceL = 0,
        kAdvanceZ,
        kAdvanceX,
        kAdvanceY,
        kAdvanceR,
        kAdvanceButtonCount
    };

    // Info display text sizes.
    enum InfoSize {
        kInfoSmall = 0,
        kInfoMedium,
        kInfoLarge,
        kInfoSizeCount
    };

    // Display > Frame Meter (extra/frame_meter.*).
    enum FrameMeterMode {
        kFrameMeterOff = 0,
        kFrameMeterOn,
        kFrameMeterCpu,
        kFrameMeterModeCount
    };

    // Display > Combo Counter (native HUD + OSD True vs. String mode).
    enum ComboCounterMode {
        kComboCounterOff = 0,
        kComboCounterTrue = 1,
        kComboCounterString = 2,
        kComboCounterModeCount = 3
    };

    // General page and its Ledgedash HUD page.
    struct GeneralSettings {
        u16 playerPercent;        // 0-999
        u8 lockPlayerPercent;     // 0/1
        u8 frameAdvance;          // 0/1
        u8 ledgeHud;              // 0/1
        u8 ledgeMaxFrames;        // cells in the bar, 30-64
        u8 ledgeGalint;           // 0/1: GALINT cells after the landing
        u8 ledgePanel;            // 0/1: the info panel beside the bar
        u8 cameraMode;            // display::CameraMode
        u8 gameSpeed;             // display::Speed
        u8 moveStaling;           // 0/1
        u8 diDisplay;             // 0/1
        u8 playerInfiniteShields; // cpu::InfiniteShields (Off / On Until Hit / On)
        u8 offlineVersus;         // 0/1: opt-in read-only displays in local offline Versus
        u8 frameMeter;             // FrameMeterMode (0 Off, 1 P1, 2 CPU)
        u8 comboCounter;          // ComboCounterMode (0 Off, 1 True, 2 String (45f); default 0 in Lab, 1 in Combo Lab)
    };

    // Controls > Menu Style.
    enum MenuStyle {
        kMenuStyleRail = 0,
        kMenuStyleTabs = 1,
        kMenuStyleCount
    };

    // Controls page.
    struct ControlSettings {
        u8 advanceButton; // AdvanceButton
        u8 advanceDelay;  // frames the Frame Advance Button is held before the game runs
        u8 startOpensMenu; // reserved (Start always opens Training Lab; kept at 1 for Area 2 save ABI)
        u8 dpadLeft;       // savestate::DpadLeft
        u8 dpadRight;      // savestate::DpadRight
        u8 rewindButton; // RewindButton
        u8 dpadUp;         // DpadUp
        u8 dpadDown;       // DpadDown
        u8 allowCodeMenu;  // 0: blocked in Training (default); 1: L+R+D-pad Down allowed
        u8 menuStyle;      // MenuStyle (0: Sidebar, 1: Top Tabs)
        u8 skipReadyGo;       // 0: Off (default); 1: Skip 62f "READY... GO!" lockout in Training
        u8 replayTakeover;    // 0: Off; 1: Replay Takeover in local sqReplay (default On)
        u8 drillSuccessSound; // game::DrillSuccessCue (0 Off, 1 Confirm [def], 2 Chime, 3 Clang, 4 Snap)
        u8 drillMissSound;    // game::DrillMissCue (0 Off, 1 Beep [def], 2 Tick, 3 Buzz)
        u8 hideShortReplays;  // 0: Off; 1: Hide <30s SD replays in SD Replays browser (default On)
        u8 snapbackFilter;    // 0: Off (default); 1: OEM GameCube stick snapback compensation
    };

    enum RewindButton {
        kRewindNone = 0,
        kRewindZ,
        kRewindL,
        kRewindR,
        kRewindX,
        kRewindY,
        kRewindButtonCount
    };
    enum DpadUp { kUpTaunt = 0, kUpNone = 1, kUpGiveItem = 2, kUpRandomCpu = 3, kUpCount = 4 };
    // Value 1 stays Frame Advance so existing SD saves keep their FA bind; 0 is Place CPU default.
    enum DpadDown {
        kDownPlaceCpu = 0,
        kDownFrameAdvance = 1,
        kDownNone = 2,
        kDownGiveItem = 3,
        kDownRandomCpu = 4,
        kDownCount = 5
    };

    // Controls > Frame Advance / Frame Rewind conflict check & UI-order mapping
    // (preserves Area 2 ControlSettings SD save ABI while showing L/R/Z/X/Y order).
    static inline u8 advanceButtonStoredToUi(u8 stored)
    {
        static const u8 kMap[kAdvanceButtonCount] = {0u, 2u, 3u, 4u, 1u};
        return stored < kAdvanceButtonCount ? kMap[stored] : 0u;
    }

    static inline u8 advanceButtonUiToStored(u8 uiIdx)
    {
        static const u8 kMap[kAdvanceButtonCount] = {
            kAdvanceL, kAdvanceR, kAdvanceZ, kAdvanceX, kAdvanceY
        };
        return uiIdx < kAdvanceButtonCount ? kMap[uiIdx] : static_cast<u8>(kAdvanceL);
    }

    static inline u8 rewindButtonStoredToUi(u8 stored)
    {
        static const u8 kMap[kRewindButtonCount] = {0u, 3u, 1u, 2u, 4u, 5u};
        return stored < kRewindButtonCount ? kMap[stored] : 0u;
    }

    static inline u8 rewindButtonUiToStored(u8 uiIdx)
    {
        static const u8 kMap[kRewindButtonCount] = {
            kRewindNone, kRewindL, kRewindR, kRewindZ, kRewindX, kRewindY
        };
        return uiIdx < kRewindButtonCount ? kMap[uiIdx] : static_cast<u8>(kRewindNone);
    }

    static inline bool frameAdvRewindConflict(u8 advanceBtn, u8 decrementBtn)
    {
        static const u8 kDecToAdv[kRewindButtonCount] = {
            0xFF, kAdvanceZ, kAdvanceL, kAdvanceR, kAdvanceX, kAdvanceY
        };
        return decrementBtn != kRewindNone && decrementBtn < kRewindButtonCount
               && kDecToAdv[decrementBtn] == advanceBtn;
    }

    // Display > Match HUD (leftmost default On = 0; session-only, zero SD break).
    enum MatchHudMode {
        kMatchHudOn = 0,
        kMatchHudTimerOnly = 1,
        kMatchHudOff = 2,
        kMatchHudModeCount = 3
    };

    // Study-mode telemetry visibility (Paused / Frame-Advance study loop gating).
    enum StudyDisplayMode {
        kStudyOff = 0,
        kStudyFrameAdv = 1,
        kStudyAlways = 2,
        kStudyModeCount = 3
    };

    inline bool studyDisplayActive(u8 mode, bool inFrameAdv)
    {
        return mode == kStudyAlways || (mode == kStudyFrameAdv && inFrameAdv);
    }

    // Display > Hitbox Colors (colors only; launch arrows live in inputViewerOpts.hitboxArrows).
    enum HitboxColorMode {
        kHitboxColorDefault = 0,
        kHitboxColorProperty,
        kHitboxColorPriority,
        kHitboxColorModeCount
    };

    // Display > DI Guides (opt-in background trajectory guides behind slim Live DI).
    enum DiGuideMode {
        kDiGuideOff = 0,           // Pure 1-line slim Live DI only (default)
        kDiGuideSurvival = 1,      // + Survival DI guide
        kDiGuideSurvivalCombo = 2, // + Survival & Combo DI guides
        kDiGuideAll = 3,           // + Survival, Combo, & No-DI guides
        kDiGuideModeCount = 4
    };

    // Display > Advanced / Debug > PSA Debugger.
    enum PsaInspectorTarget {
        kPsaOff = 0,
        kPsaP1,
        kPsaCpu,
        kPsaTargetCount
    };

    // Display Options page and the Debug page.
    struct DisplaySettings {
        u8 debugOverlay; // 0/1
        u8 hud;          // MatchHudMode (0 On, 1 Timer Only, 2 Off)
        u8 hitboxes;     // display::Who
        u8 models;       // display::Who: whose models are shown
        u8 envCollision; // 0/1
        u8 stageModel;   // 0/1
        u8 effects;      // 0/1
        u8 heatmap;            // display::Who: whose attack hitboxes enter the heatmap
        u8 heatmapBounds;      // 0/1: world-space AABB reach outline
        u8 heatmapOpacity;     // 20-100 (%)
        u8 heatmapColorFrames; // 1-30 (frames per color band)
        u8 grabVisualizer;     // display::Who (0 Off, 1 P1, 2 CPU, 3 Both)
        u8 inputViewer;        // display::Who (0 Off, 1 P1, 2 CPU, 3 Both)
        u8 hitboxColorMode;    // HitboxColorMode (0 Classic, 1 Sweetspots, 2 Priority)
        u8 diVectorMode;       // DiGuideMode (0 Off, 1 Survival, 2 Surv+Combo, 3 All+NoDI)
        u8 psaInspector;       // PsaInspectorTarget (0 Off, 1 P1, 2 CPU)
    };

    // HMN / CPU Info Display pages, one per side.
    struct InfoSettings {
        u8 preset;          // ui::InfoPreset
        u8 size;            // InfoSize
        u8 rows[kInfoRows]; // ui::InfoValue per row
        u8 reserved[6];
    };

    // Display > Theme: OSD card style (stored in OsdSettings::bgAlpha; 0=Bare Text, 1=Smoked ~55%, 2=Solid ~88%).
    enum OsdStyle {
        kOsdStyleBare = 0,
        kOsdStyleSmoked = 1,
        kOsdStyleSolid = 2,
        kOsdStyleCount = 3
    };
    // Legacy enum retained for SD storage constants; OSD chrome is pure neutral monochrome.
    enum OsdBgColor {
        kOsdBgTeal = 0,
        kOsdBgDarkSlate,
        kOsdBgBrawlNavy,
        kOsdBgCharcoal,
        kOsdBgBlack,
        kOsdBgCrimson,
        kOsdBgViolet,
        kOsdBgColorCount
    };
    enum {
        kOsdAlphaMax = kOsdStyleCount - 1,
        kDefaultOsdAlpha = kOsdStyleSmoked,
        kDefaultOsdBgColor = kOsdBgCharcoal
    };

    // Controls > Menu Accent: Lab Menu accent palette presets.
    enum MenuAccent {
        kMenuAccentTeal = 0, // P+ Teal (default)
        kMenuAccentNavy,     // Brawl Navy
        kMenuAccentViolet,   // Subspace Violet
        kMenuAccentCrimson,  // Crimson Steel
        kMenuAccentCustom,   // SD Custom (/Project+/tm/themes/custom.ini)
        kMenuAccentCount
    };

    // Display > Theme: Info Display background color presets.
    enum InfoBgColor {
        kInfoBgDefault = 0, // Dark Slate #121822 (exact default)
        kInfoBgTeal,        // P+ Teal
        kInfoBgNavy,        // Brawl Navy
        kInfoBgCharcoal,    // Charcoal
        kInfoBgBlack,       // Black
        kInfoBgViolet,      // Violet
        kInfoBgCrimson,     // Crimson
        kInfoBgColorCount
    };

    // Display > Theme: Info Display background opacity presets (0 = 40% / 0x6C default).
    enum InfoAlpha {
        kInfoAlphaDefault = 0,
        kInfoAlpha0,
        kInfoAlpha20,
        kInfoAlpha40,
        kInfoAlpha60,
        kInfoAlpha80,
        kInfoAlpha100,
        kInfoAlphaCount
    };

    // Display > Theme: Colorblind accessibility palette mode.
    enum ColorblindMode {
        kColorblindOff = 0,
        kColorblindDeuteran,
        kColorblindProtan,
        kColorblindTritan,
        kColorblindCount
    };

    // Display > Overlays & Bars > Input Timing Bar mode (single-focus only).
    enum TimingBarMode {
        kTimingBarOff = 0,
        kTimingBarLCancel,
        kTimingBarWavedash,
        kTimingBarCount
    };

    // OSDs > OSD Preset (leftmost default Off = 0; Custom = 7 display-only).
    enum OsdPreset {
        kOsdPresetOff = 0,
        kOsdPresetEssentials,
        kOsdPresetMovement,
        kOsdPresetDefense,
        kOsdPresetCustom1,
        kOsdPresetCustom2,
        kOsdPresetCustom3,
        kOsdPresetCustom,
        kOsdPresetCount,
        kOsdPresetAllOff = kOsdPresetOff
    };

    enum {
        kOsdCustomSlotCount = 3,
        kOsdCustomSavedBit = 0x80000000u
    };

    // Display > Overlays & Bars > Effect Style (self-terminating native ef_common particle styles).
    enum MovementFxStyle {
        kMovementFxStyleFlash = 0,    // Minimal Brawl flash (spflash / smash_flash)
        kMovementFxStyleStarlight,    // Small, subtle pre2-style star sparkle
        kMovementFxStyleBlossomSmall, // Compact Lip's Stick floral + star sparkle
        kMovementFxStyleBlossom,      // Full Lip's Stick floral + star burst
        kMovementFxStyleWarpStar,     // Full pre2-style Warp Star sparkle burst
        kMovementFxStyleCount
    };

    // Bitmask flags in OsdPresetsSettings::flags (byte 479).
    enum OsdFlag {
        kOsdFlagShowCpu = 1 << 0,          // 0 = P1 Only (default), 1 = P1 + CPU OSDs
        kOsdFlagMissesOnly = 1 << 1,       // 1 = suppress green/hit timing OSDs, show misses only
        kOsdFlagFadeOverFighters = 1 << 2, // 1 = OSDs > Fade Over Fighters: On
        kOsdFlagOnboardShift = 3,
        kOsdFlagOnboardMask = 3 << 3,      // 2-bit Lab Menu open count (0..3; 3 = graduated forever)
        kOsdOnboardGraduated = 3,
        kOsdFlagRolling = 1 << 5,          // 0 = Pinned (default), 1 = Rolling FIFO OSD stack
        kOsdFlagWdNoShGrace = 1 << 6,      // 0 = Short-Hop 1f Grace On (default), 1 = Off
        kOsdFlagsAll = kOsdFlagShowCpu | kOsdFlagMissesOnly | kOsdFlagFadeOverFighters | kOsdFlagOnboardMask
                       | kOsdFlagRolling | kOsdFlagWdNoShGrace
    };

    struct OsdPresetsSettings {
        u32 customMask[kOsdCustomSlotCount]; // bits 0..30 = OSD toggles (22 used), bit 31 = kOsdCustomSavedBit
        u8 movementFxStyle;                 // MovementFxStyle (0..4, default kMovementFxStyleFlash)
        u8 rarOsd;                           // 0 Off, 1 On: RAR OSD
        u8 bReverseOsd;                      // 0 Off, 1 On: B-Reverse / Wavebounce OSD
        u8 flags;                            // OsdFlag bitmask (default 0 = P1 Only)
    };

    // Display > Overlays & Bars > Movement FX (native ef_common visual cue).
    enum MovementFxMode {
        kMovementFxOff = 0,
        kMovementFxWavedash,
        kMovementFxShorthop,
        kMovementFxBoth,
        kMovementFxCount
    };

    // OSD Menu page.
    struct OsdSettings {
        u8 position;           // osd::Position
        u8 frameAdvantage;     // 0/1: on shield
        u8 frameAdvantageOnHit; // 0/1
        u8 advantageTolerance; // frames, 0-5
        // The other messages, each 0/1.
        u8 wavedash;
        u8 lCancel;
        u8 actOos;
        u8 actOoLag;
        u8 jumpCancel;
        u8 fastfall;
        u8 comboCounter;
        u8 sdi;
        u8 ledgedashInfo;
        u8 actOoHitstun;
        u8 actOoAirborne;
        u8 dashback;
        u8 powershield;
        u8 lockoutTimers;
        u8 boostGrab;
        u8 grabBreakout;
        u8 itemThrow;
        u8 maxMessages; // 1-6 per player (osd::kPerPlayer, default 4)
        u8 bgColor;     // OsdBgColor (0..6, default kDefaultOsdBgColor = kOsdBgDarkSlate)
        u8 bgAlpha;     // OsdStyle (0 Bare Text, 1 Smoked [default], 2 Solid)
        u8 menuAccent;  // MenuAccent (0..4, default kMenuAccentTeal; 4 = SD Custom)
        u8 infoBgColor; // InfoBgColor (0..6, default kInfoBgDefault)
        u8 infoBgAlpha; // InfoAlpha (0..6, default kInfoAlphaDefault = 40%)
        u8 timingBar;    // TimingBarMode (0..2, default kTimingBarOff)
        u8 preset;         // OsdPreset (0..4, default kOsdPresetOff)
        u8 movementFx;    // MovementFxMode (0..3, default kMovementFxOff)
        u8 colorblindMode; // ColorblindMode (0..3, default kColorblindOff)
        u8 suggestedOsds;  // 0/1 (default 1: auto-enable relevant OSDs in dedicated drills/scenarios)
    };

    // CPU Options and its subpages (Tech, Advanced Counter).
    struct CpuSettings {
        u16 percent;    // 0-999
        u8 lockPercent; // 0/1
        cpu::CpuOptions options; // the lab's CPU control (main/cpu/cpu_settings.h)
    };

    // Lab > Savestates > Savestate RNG.
    enum SavestateRng {
        kSavestateRngExact = 0, // Deterministic: keep captured PRNG seeds verbatim (default)
        kSavestateRngFresh = 1, // Re-seed Brawl's PRNG on quick-slot load (Recordings stay exact)
        kSavestateRngCount = 2
    };

    // Recording, savestates and their subpages. Choice values are the
    // indices of the rows' labels in ui/pages/recording.cpp and its subpages.
    struct RecordingSettings {
        u8 randomPercent[kSideCount]; // up to this much damage added on each savestate load or restore
        u8 hmnMode;          // Off, Record, Playback, Re-Record
        u8 hmnSlot;          // 0 Random, 1-12
        u8 cpuMode;          // Off, Control, Record, Playback, Re-Record
        u8 cpuSlot;          // 0 Random, 1-12
        u8 mirrored;         // Off, On, Random
        u8 cpuCounter;       // Off, After Playback Ends, On CPU Hit, On HMN Hit, On Any Hit
        u8 loop;             // 0/1
        u8 autoRestore;      // Off, Playback Ends, CPU Counters
        u8 startPaused;      // 0/1
        u8 takeover;         // Stored: 0 Player, 1 CPU, 2 Off (UI Cancel on Input: Off / Player / CPU)
        u8 hmnChance[6];     // percent per slot 1-6 (Random)
        u8 cpuChance[6];
        u8 manageSide;       // Recording Slots: P1, CPU
        u8 manageSlot;       // 0-11
        u8 manageCopyTo;     // 0-11
        u8 startOnFirstInput; // 0/1: arm recording until first non-neutral input
        u8 hmnChanceExt[6];  // percent per slot 7-12 (Random; additive inside reserved)
        u8 cpuChanceExt[6];
        u8 respawnAutoDrop;  // 0: Off (default); 1: Auto-drop P1 off angel platform when neutral
        u8 savestateRng;     // SavestateRng (0 Exact [default], 1 Fresh)
        u8 reserved[22];
    };

    enum { kOverlayGroups = 17 };

    // HMN / CPU Color Overlays, one per side: a choice per state group
    // (ui::OverlayChoice), in the page's order.
    struct OverlaySettings {
        u8 preset; // 0 Off, 1 Actionable, 2 Audio Cues, 3 Movement, 4 Custom
        u8 groups[kOverlayGroups];
        u8 reserved[2];
    };

    // Tech invisibility (shown on Tech Options).
    enum TechInvisibility {
        kTechInvisOff = 0,
        kTechInvisCpu,
        kTechInvisAll,
        kTechInvisFlash,
        kTechInvisCount
    };

    // CPU pre-tech aerial drift while tumbling before landing.
    enum PreTechDrift {
        kPreTechDriftOff = 0,
        kPreTechDriftRandom,
        kPreTechDriftIn,
        kPreTechDriftOut,
        kPreTechDriftTowardTech,
        kPreTechDriftAwayTech,
        kPreTechDriftCount
    };

    struct TechInvisSettings {
        u8 mode;         // TechInvisibility
        u8 delay;        // delay in frames after the distinguishable frame, 0-15
        u8 preTechDrift; // PreTechDrift
        u8 reserved;
    };

    // Character RNG page: what a character's random move gives. 0 is the
    // game's own choice in every row. The turnip's faces are in the order
    // of the turnip's own face numbers, which is also the order of their
    // thrown damage (extra/character_rng.cpp).
    enum PeachTurnip {
        kTurnipDefault = 0,
        kTurnipSmile,
        kTurnipTEyes,
        kTurnipLineEyes,
        kTurnipCircleEyes,
        kTurnipArchedEyes,
        kTurnipWinky,
        kTurnipDotEyes,
        kTurnipStitchFace,
        kTurnipMrSaturn,
        kPeachTurnipCount
    };
    enum PeachSmash {
        kSmashDefault = 0,
        kSmashGolfClub,
        kSmashFryingPan,
        kSmashTennisRacket,
        kPeachSmashCount
    };
    enum GnwHammer {
        kHammerDefault = 0,
        kHammerRandomOdd = 10,
        kHammerRandomEven = 11,
        kHammerRandomFresh = 12,
        kGnwHammerCount = 13
    };
    enum LuigiMisfire {
        kMisfireDefault = 0,
        kMisfireAlways,
        kMisfireNever,
        kMisfireStoredReady,
        kMisfireRandom4To7,
        kLuigiMisfireCount
    };
    struct CharacterRngSettings {
        u8 peachTurnip;  // PeachTurnip
        u8 peachSmash;   // PeachSmash
        u8 gnwHammer;    // 0 Default, 1-9 Judge, 10..12 Random Odd/Even/Fresh
        u8 luigiMisfire; // LuigiMisfire
    };

    // Stage Options page (extra/stage_options.cpp): 0 is the stage's own
    // default / normal cycle in every field.
    enum StageHazardMode {
        kStageHazardDefault = 0,
        kStageHazardOn,
        kStageHazardOff,
        kStageHazardCount
    };

    // Fountain of Dreams side platform heights (exact P+ 3.2.1 STDT[20] frames:
    // 0, 39, 43, 57, 64, 75).
    enum StageFodHeight {
        kFodDefault = 0,
        kFodHidden,
        kFodLowest,
        kFodLeftDefault,
        kFodAverage,
        kFodRightDefault,
        kFodHighest,
        kFodHeightCount
    };

    enum {
        kStagePlatCycle = 0,
        kStagePlatFreeze = 1,
        kStagePlatMaxChoices = 5
    };

    // Stage & Cast > Wolf Flash Guide (3D Side-B trajectory & sweetspot visual).
    enum WolfFlashGuideMode {
        kWolfFlashOff = 0,
        kWolfFlashSideB,  // Active during Side-B startup/dash + 45f post-flash sweetspot ghost
        kWolfFlashAlways, // Live 3-angle aim preview (great off F-Throw) + Side-B + result ghost
        kWolfFlashCount
    };

    // Stage & Cast > Items (universal General Lab item spawner; matches extra::ItemChoice).
    enum LabItemChoice {
        kLabItemAuto = 0,
        kLabItemBanana = 1,
        kLabItemPeachTurnip = 2,
        kLabItemLinkBomb = 3,
        kLabItemSnakeGrenade = 4,
        kLabItemBobOmb = 5,
        kLabItemMrSaturn = 6,
        kLabItemCapsule = 7,
        kLabItemBat = 8,
        kLabItemChoiceCount = 9
    };

    enum LabItemFuse {
        kLabItemFuseNormal = 0,
        kLabItemFuseInfinite = 1,
        kLabItemFuseCount = 2
    };

    enum KirbyCopyHat {
        kKirbyCopyDefault = 0,
        kKirbyCopyOpponent = 1,
        kKirbyCopyCount = 2
    };

    struct StageOptionsSettings {
        u8 hazards;        // StageHazardMode (0 Default, 1 On, 2 Off)
        u8 platformMode;   // 0 Cycle, 1 Freeze, 2..4 per-stage preset
        u8 fodLeft;        // StageFodHeight (0..6)
        u8 fodRight;       // StageFodHeight (0..6)
        u8 wolfFlashGuide; // WolfFlashGuideMode (0 Off, 1 Side-B, 2 Always)
        u8 ledgeGrabBox;   // display::Who (0 Off, 1 P1, 2 CPU, 3 Both)
        u8 labItemChoice;  // ItemChoice (0 Auto, 1..8 universal items; session-only)
        u8 labItemFuse;    // ItemFuseMode (0 Normal, 1 Infinite; session-only)
        u8 kirbyCopyHat;   // KirbyCopyHat (0 Default, 1 Opponent; session-only)
        u8 reserved[7];
    };

    // Combo Trainer floating meter bitmask (7 bits).
    enum ComboMeterBit {
        kMeterHitlag = 1 << 0,
        kMeterHitstun = 1 << 1,
        kMeterShieldstun = 1 << 2,
        kMeterDi = 1 << 3,
        kMeterIasa = 1 << 4,
        kMeterLedgeIntang = 1 << 5,
        kMeterIntang = 1 << 6,
        kMeterAll = 0x7F
    };

    // Combo Trainer non-random reset damage source.
    enum ComboDamageMode {
        kComboDmgCpu = 0,    // mirror CPU > CPU Damage
        kComboDmgCustom = 1, // apply ComboTrainerSettings::fixedDamage
        kComboDmgModeCount
    };

    // Combo Trainer post-hitstun reset delay before warping back.
    enum ComboResetDelay {
        kComboDelayInstant = 0,
        kComboDelay15 = 1,
        kComboDelay30 = 2, // default
        kComboDelay45 = 3,
        kComboDelay60 = 4,
        kComboDelayCount
    };

    // Combo Trainer CPU behavior during the post-hitstun escape window.
    enum ComboPostEscape {
        kComboEscapeDodge = 0,      // default: airdodge / spotdodge escape
        kComboEscapeJump = 1,       // authentic P+ jump away / short hop (airdodge if no DJ left)
        kComboEscapeCounter = 2,    // run normal CPU Ground/Air Counter settings
        kComboEscapeCustomPool = 3, // randomly pick from CPU Custom Counter Pool
        kComboEscapeNone = 4,       // passive
        kComboEscapeCount
    };

    // Edgeguard / Recovery Trainer AI mixup profile.
    enum RecoveryMixup {
        kRecMixupMixed = 0, // default
        kRecMixupLow = 1,   // sweetspot low
        kRecMixupHigh = 2,  // recover high
        kRecMixupDirect = 3,// direct to ledge/stage
        kRecMixupCount
    };

    // Combo Trainer reset target when a combo drops or resets.
    enum ComboResetTarget {
        kComboResetBoth = 0,      // P1 + CPU (default: restore both anchors & damage)
        kComboResetCpuOnly = 1,   // CPU Only (leave P1 where they are)
        kComboResetSavestate = 2, // Savestate (load quick savestate if saved, else P1 + CPU)
        kComboResetTargetCount
    };

    // Combo Trainer backend settings (src/extra/combo_lab.*).
    struct ComboTrainerSettings {
        u8 enabled;              // 0/1
        u8 resetTarget;          // ComboResetTarget (default 0 = P1 + CPU)
        u8 fixPosition;          // 0/1: reset on hitstun drop
        u8 randomizePosition;    // 0/1: pick random safe stage position on reset
        u8 randOnGround;         // 0/1: constrain random reset position to floor/platforms
        u8 randomizeDamage;      // 0/1: randomize CPU damage (0-99%) on reset
        u8 recoveryTrainer;      // 0/1: loop offstage recovery spawns with PPlusAI
        s8 comboTimerAdjustment; // -60..60 frame offset on hitstun reset timer
        u16 fixedDamage;         // 0..999 fixed damage applied on reset when fixedDamageMode == Custom
        u8 enabledMeters;        // 7-bit ComboMeterBit mask (independent of comboTrainer.enabled)
        u8 fixedDamageMode;      // ComboDamageMode (0 Use CPU %, 1 Custom %)
        u8 resetDelay;           // ComboResetDelay (default 2 = 30f)
        u8 postHitstunEscape;    // ComboPostEscape (default 0 = Dodge)
        u8 recoveryMixup;        // RecoveryMixup (default 0 = Mixed)
        u8 meterNumbers;         // StudyDisplayMode (0 Off, 1 Frame Adv, 2 Always)
    };

    // Fighter Mechanics (extra/fighter_mechanics.*): per-fighter charge,
    // resource, float, and RNG overrides. 0 is Default (untouched) everywhere.
    enum MechToggle { kMechDefault = 0, kMechAlways, kMechToggleCount };
    enum Charge2 { kCharge2Default = 0, kCharge2Empty, kCharge2Full, kCharge2Count };
    enum Charge3 { kCharge3Default = 0, kCharge3Empty, kCharge3Half, kCharge3Full, kCharge3Count };
    enum WarioWaft {
        kWarioWaftDefault = 0,
        kWarioWaftEmpty,
        kWarioWaftSmall,
        kWarioWaftHalf,
        kWarioWaftFull,
        kWarioWaftCount
    };
    enum GnwBucket { kBucketDefault = 0, kBucketEmpty, kBucket1, kBucket2, kBucketFull, kGnwBucketCount };
    enum SamusBeam { kBeamDefault = 0, kBeamPlasma, kBeamIce, kSamusBeamCount };
    enum LucarioAura { kAuraDefault = 0, kAura0, kAura1, kAura2, kLucarioAuraCount };
    enum RobBeam { kRobBeamDefault = 0, kRobBeamUncharged, kRobBeamNormal, kRobBeamSuper, kRobBeamCount };
    enum LucasOffense { kOffenseDefault = 0, kOffenseOff, kOffenseCharged, kLucasOffenseCount };
    enum SheikNeedles { kNeedlesDefault = 0, kNeedles0, kNeedles6, kSheikNeedlesCount };
    enum DededeWaddle { kWaddleDefault = 0, kWaddleDee, kWaddleDoo, kWaddleGordo, kDededeWaddleCount };
    enum SnakeCypher {
        kSnakeCypherDefault = 0,
        kSnakeCypherUnlimited = 1,
        kSnakeCypherDecay1 = 2,
        kSnakeCypherDecay2 = 3,
        kSnakeCypherDecay3 = 4,
        kSnakeCypherDecay4 = 5,
        kSnakeCypherDecay5 = 6,
        kSnakeCypherDecay6 = 7,
        kSnakeCypherCount = 8
    };
    enum OlimarPikmin {
        kPikminDefault = 0,
        kPikminRed,
        kPikminYellow,
        kPikminBlue,
        kPikminWhite,
        kPikminPurple,
        kOlimarPikminCount
    };
    enum OlimarMaturity {
        kPikminMaturityDefault = 0,
        kPikminLeaf,
        kPikminBud,
        kPikminFlower,
        kOlimarMaturityCount,       // 4: 2-bit per-color / per-slot choices (Default / Leaf / Bud / Flower)
        kPikminRandom = 4,          // Global olimarMaturity only: random Leaf/Bud/Flower per Pikmin per rep
        kOlimarGlobalMaturityCount = 5
    };
    enum OlimarDpadMode {
        kOlimarDpadOff = 0,
        kOlimarDpadPluck,
        kOlimarDpadPresets,
        kOlimarDpadModeCount
    };
    enum OlimarStartSlot {
        kStartSlotDefault = 0,
        kStartSlotRed,
        kStartSlotYellow,
        kStartSlotBlue,
        kStartSlotWhite,
        kStartSlotPurple,
        kStartSlotEmpty,
        kOlimarStartSlotCount
    };
    enum {
        kOlimarPullPoolAll = 0x1F,
        kOlimarPresetCount = 16
    };

    struct FighterMechanicsSettings {
        u8 peachFloat;       // MechToggle (Default / Always)
        u8 gnwBucket;        // GnwBucket (Default / Empty / 1 / 2 / Full)
        u8 samusCharge;      // Charge3 (Default / Empty / Half / Full)
        u8 samusBeam;        // SamusBeam (Default / Plasma / Ice)
        u8 samusAirBombs;    // MechToggle (Default / Unlimited)
        u8 mewtwoShadowBall; // Charge3 (Default / Empty / Half / Full)
        u8 mewtwoHover;      // MechToggle (Default / Unlimited)
        u8 lucarioAura;      // LucarioAura (Default / 0 / 1 / 2)
        u8 lucarioSphere;    // Charge2 (Default / Empty / Full)
        u8 warioWaft;        // WarioWaft (Default / Empty / Small / Half / Full)
        u8 dkPunch;          // Charge2 (Default / Empty / Full)
        u8 ivysaurSolarbeam; // Charge3 (Default / Empty / Half / Full)
        u8 robAirBoosts;     // MechToggle (Default / Unlimited)
        u8 robGyro;          // Charge2 (Default / Empty / Full)
        u8 robBeam;          // RobBeam (Default / Uncharged / Normal / Super)
        u8 lucasOffenseUp;   // LucasOffense (Default / Off / Charged)
        u8 squirtleWaterGun; // Charge2 (Default / Empty / Full)
        u8 sheikNeedles;     // SheikNeedles (Default / 0 / 6)
        u8 dededeWaddle;     // DededeWaddle (Default / Waddle Dee / Waddle Doo / Gordo)
        u8 snakeTranq;       // MechToggle (Default / Unlimited)
        u8 snakeCypher;      // SnakeCypher (Default / Unlimited / Decay 1..6)
        u8 ganonFloat;        // MechToggle (Default / Unlimited)
        u8 reservedNanaThrow; // reserved (P+ 3.2.1b Nana has 0 throw RNG)
        u8 olimarPikmin;           // legacy single-color override (0..5)
        u8 olimarMaturity;         // OlimarMaturity (global Set All + old-save compat)
        u8 olimarPullAndWhistle;   // bits 0..4: Pull Pool R/Y/B/W/P (0 -> 0x1F); bits 5..7: Whistle/Lead 0..5
        u16 olimarColorMatAndMode; // bits 0..9: 5x 2-bit per-color maturity; bits 10..11: D-Pad Mode; bits 12..15: slot 0..1 stage (0..3)
        u16 olimarStartLineup;     // bits 0..11: 4x 3-bit start slots (0..6); bits 12..15: slot 2..3 stage (0..3)
        u16 olimarDpadPresets;     // 4x 4-bit preset IDs (0..15): Up, Down, Left, Right
    };

    enum {
        kDrillOsdDrillCount = 17,     // drills 1..17 -> slots 0..16
        kDrillOsdScenarioCount = 10,  // scenarios 1..10 -> slots 17..26
        kDrillOsdSlotCount = 28       // 28 * 8 = 224 B (1 spare slot: 27)
    };

    struct DrillOsdSlot {
        u32 addedMask; // 20-bit OSD mask explicitly enabled for this mode
        u32 mutedMask; // 20-bit OSD mask explicitly muted for this mode
    };

    struct DrillOsdSettings {
        DrillOsdSlot slots[kDrillOsdSlotCount]; // 224 B (<= 255 B u8 AreaDef limit)
    };

    // Input Viewer and Lab display/assist options (Area 19, zero existing offset shifts).
    enum InputViewerMode {
        kViewerModeActions = 0, // Post-remapping fighter actions on canonical GCC
        kViewerModeRawPad,      // Literal physical polled pad and native layout
        kViewerModeCount
    };

    enum AutoFadeMode {
        kAutoFadeOff = 0,
        kAutoFadeOn,
        kAutoFadeCount
    };

    enum ThreatTriggerMode {
        kThreatTrigOff = 0,
        kThreatTrigApproachPoke,
        kThreatTrigBurstDash,
        kThreatTrigAntiAirJump,
        kThreatTrigLedgeTrap,
        kThreatTrigCount
    };

    struct InputViewerSettings {
        u8 mode;               // InputViewerMode (0 Actions, 1 Raw Pad)
        u8 labels;             // 0 Off (shapes and colors only), 1 On (button letters)
        u8 moveFrameData;      // StudyDisplayMode (0 Off, 1 Frame Adv, 2 Always) for Frame Meter Move Data
        u8 hitboxArrows;       // StudyDisplayMode (0 Off, 1 Frame Adv, 2 Always) for Hitbox Launch Arrows
        u8 fighterTechOverlay; // 0 Off (default), 1 On (Fighter-Specific Tech visual guides)
        u8 threatRange;        // 0 Off, 1 P1, 2 CPU, 3 Both (2D Threat Range bubbles)
        u8 autoFade;         // AutoFadeMode (0 Off, 1 Auto-Fade)
        u8 threatTrigger;      // ThreatTriggerMode (0 Off .. 4 Ledge Trap)
    };

    // Per-fighter sandbox kits and Start Holding Item (Area 20, zero offset shifts).
    enum BowserFireball { kBowserFireDefault = 0, kBowserFireEmpty, kBowserFireAlwaysReady, kBowserFireCount };
    enum WarioManWaft { kWarioManWaftDefault = 0, kWarioManWaftEmpty, kWarioManWaftHalf, kWarioManWaftFull, kWarioManWaftCount };
    enum IkeQdCharge { kIkeQdDefault = 0, kIkeQdHoldableFull, kIkeQdInstantFull, kIkeQdCount };
    enum IcNanaState { kIcNanaDefault = 0, kIcNanaAutoRevive, kIcNanaSoloPopo, kIcNanaStateCount };
    enum IcNanaOffset { kIcOffsetDefault = 0, kIcOffsetClose, kIcOffsetMid, kIcOffsetEdge, kIcOffsetCount };
    enum IcNanaAi { kIcAiMatch = 0, kIcAiHoldSpot, kIcAiCount };
    enum LuigiMisfirePower {
        kLuigiPowerDefault = 0,
        kLuigiPower27,
        kLuigiPower24,
        kLuigiPower21,
        kLuigiPower18,
        kLuigiPower15,
        kLuigiPowerCount
    };
    enum GnwBucketPower {
        kGnwPowerDefault = 0,
        kGnwPowerLow12,
        kGnwPowerMid24,
        kGnwPowerHeavy36,
        kGnwPowerMax60,
        kGnwPowerCount
    };

    struct FighterKitsSettings {
        u8 bowserFireball;       // BowserFireball
        u8 warioManWaft;         // WarioManWaft
        u8 zssFlipJump;          // MechToggle
        u8 ikeQdCharge;          // IkeQdCharge
        u8 knucklesGlide;        // MechToggle
        u8 mkGlide;              // MechToggle
        u8 pitGlide;             // MechToggle
        u8 charizardGlide;       // MechToggle
        u8 olimarShuffleOnReset; // 0 Off, 1 On
        u8 icNanaState;          // IcNanaState
        u8 icNanaOffset;         // IcNanaOffset
        u8 icNanaAi;             // IcNanaAi
        u8 luigiMisfirePower;    // LuigiMisfirePower
        u8 luigiCyclone;         // MechToggle
        u8 gnwBucketPower;       // GnwBucketPower
        u8 startHoldingItem;     // 0 Off, 1 On
    };

    // Persisted Brawl save-file name tag whose control layout + rumble applies
    // during Replay Takeover (all zeros = "Replay", use the replay's own controls).
    struct ReplayControlsSettings {
        u16 tag[5];  // 5 UTF-16BE chars (NUL-padded, tag[0] == 0 -> Replay)
        u16 reserved;
    };

    enum InputHistoryMode {
        kInputHistOff = 0,
        kInputHistLeft,
        kInputHistRight,
        kInputHistCount
    };

    // Fighting-game style Input History tape preferences (Area 22, zero offset shifts).
    struct InputHistorySettings {
        u8 mode;        // InputHistoryMode (0 Off, 1 Left, 2 Right)
        u8 bg;          // 0 Off (Bare Floating), 1 On (Smoked 0x10101090u, default On)
        u8 reserved[2];
    };

    struct Settings {
        u32 magic;   // kSettingsMagic
        u16 version; // kSettingsVersion
        u16 size;    // sizeof(Settings)
        GeneralSettings general;
        ControlSettings controls;
        DisplaySettings display;
        InfoSettings info[kSideCount];
        OsdSettings osd;
        CpuSettings cpu;
        RecordingSettings recording;
        OverlaySettings overlay[kSideCount];
        TechInvisSettings techInvis;
        CharacterRngSettings characterRng;
        cpu::CpuTables cpuTables; // Advanced Counter pages
        StageOptionsSettings stageOptions;
        ComboTrainerSettings comboTrainer;
        FighterMechanicsSettings fighterMechanics;
        OsdPresetsSettings osdPresets;
        DrillOsdSettings drillOsds;
        InputViewerSettings inputViewerOpts;
        FighterKitsSettings fighterKits;
        ReplayControlsSettings replayControls;
        InputHistorySettings inputHistory;
    };
    TM_STATIC_ASSERT(sizeof(CharacterRngSettings) == 4, tm_character_rng_settings_size);
    TM_STATIC_ASSERT(sizeof(StageOptionsSettings) == 16, tm_stage_options_settings_size);
    TM_STATIC_ASSERT(sizeof(ComboTrainerSettings) == 16, tm_combo_trainer_settings_size);
    TM_STATIC_ASSERT(sizeof(FighterMechanicsSettings) == 32, tm_fighter_mechanics_settings_size);
    TM_STATIC_ASSERT(sizeof(OsdPresetsSettings) == 16, tm_osd_presets_settings_size);
    TM_STATIC_ASSERT(sizeof(DrillOsdSlot) == 8, tm_drill_osd_slot_size);
    TM_STATIC_ASSERT(sizeof(DrillOsdSettings) == 224, tm_drill_osd_settings_size);
    TM_STATIC_ASSERT(sizeof(InputViewerSettings) == 8, tm_input_viewer_settings_size);
    TM_STATIC_ASSERT(sizeof(FighterKitsSettings) == 16, tm_fighter_kits_settings_size);
    TM_STATIC_ASSERT(sizeof(ReplayControlsSettings) == 12, tm_replay_controls_settings_size);
    TM_STATIC_ASSERT(sizeof(InputHistorySettings) == 4, tm_input_history_settings_size);

    TM_STATIC_ASSERT(sizeof(GeneralSettings) == 16, tm_general_settings_size);
    TM_STATIC_ASSERT(sizeof(ControlSettings) == 16, tm_control_settings_size);
    TM_STATIC_ASSERT(sizeof(DisplaySettings) == 16, tm_display_settings_size);
    TM_STATIC_ASSERT(sizeof(InfoSettings) == 16, tm_info_settings_size);
    TM_STATIC_ASSERT(sizeof(OsdSettings) == 32, tm_osd_settings_size);
    TM_STATIC_ASSERT(sizeof(CpuSettings) == 64, tm_cpu_settings_size);
    TM_STATIC_ASSERT(sizeof(RecordingSettings) == 64, tm_recording_settings_size);
    TM_STATIC_ASSERT(sizeof(OverlaySettings) == 20, tm_overlay_settings_size);
    TM_STATIC_ASSERT(sizeof(Settings) <= block::kSettingsEnd, tm_settings_in_their_range_of_the_block);
    TM_STATIC_ASSERT(offsetof(Settings, general) == 8, tm_settings_general_at_8);
    TM_STATIC_ASSERT(offsetof(Settings, controls) == 24, tm_settings_controls_at_24);
    TM_STATIC_ASSERT(offsetof(Settings, display) == 40, tm_settings_display_at_40);
    TM_STATIC_ASSERT(offsetof(Settings, display.heatmap) == 47, tm_settings_display_heatmap_at_47);
    TM_STATIC_ASSERT(offsetof(Settings, display.heatmapColorFrames) == 50, tm_settings_display_heatmap_color_at_50);
    TM_STATIC_ASSERT(offsetof(Settings, display.grabVisualizer) == 51, tm_settings_display_grab_viz_at_51);
    TM_STATIC_ASSERT(offsetof(Settings, display.inputViewer) == 52, tm_settings_display_input_viewer_at_52);
    TM_STATIC_ASSERT(offsetof(Settings, display.hitboxColorMode) == 53, tm_settings_display_hitbox_color_at_53);
    TM_STATIC_ASSERT(offsetof(Settings, display.diVectorMode) == 54, tm_settings_display_di_vector_at_54);
    TM_STATIC_ASSERT(offsetof(Settings, display.psaInspector) == 55, tm_settings_display_psa_inspector_at_55);
    TM_STATIC_ASSERT(offsetof(Settings, info) == 56, tm_settings_info_at_56);
    TM_STATIC_ASSERT(offsetof(Settings, osd) == 88, tm_settings_osd_at_88);
    TM_STATIC_ASSERT(offsetof(Settings, osd.bgColor) == 110, tm_settings_osd_bg_color_at_110);
    TM_STATIC_ASSERT(offsetof(Settings, osd.bgAlpha) == 111, tm_settings_osd_bg_alpha_at_111);
    TM_STATIC_ASSERT(offsetof(Settings, osd.menuAccent) == 112, tm_settings_osd_menu_accent_at_112);
    TM_STATIC_ASSERT(offsetof(Settings, osd.infoBgColor) == 113, tm_settings_osd_info_bg_color_at_113);
    TM_STATIC_ASSERT(offsetof(Settings, osd.infoBgAlpha) == 114, tm_settings_osd_info_bg_alpha_at_114);
    TM_STATIC_ASSERT(offsetof(Settings, osd.timingBar) == 115, tm_settings_osd_timing_bar_at_115);
    TM_STATIC_ASSERT(offsetof(Settings, osd.preset) == 116, tm_settings_osd_preset_at_116);
    TM_STATIC_ASSERT(offsetof(Settings, osd.movementFx) == 117, tm_settings_osd_movement_fx_at_117);
    TM_STATIC_ASSERT(offsetof(Settings, osd.colorblindMode) == 118, tm_settings_osd_colorblind_at_118);
    TM_STATIC_ASSERT(offsetof(Settings, osd.suggestedOsds) == 119, tm_settings_osd_suggested_at_119);
    TM_STATIC_ASSERT(offsetof(Settings, general.playerInfiniteShields) == 20, tm_settings_player_infinite_shields_at_20);
    TM_STATIC_ASSERT(offsetof(Settings, general.offlineVersus) == 21, tm_settings_offline_versus_at_21);
    TM_STATIC_ASSERT(offsetof(Settings, general.frameMeter) == 22, tm_settings_frame_meter_at_22);
    TM_STATIC_ASSERT(offsetof(Settings, general.comboCounter) == 23, tm_settings_combo_counter_at_23);
    TM_STATIC_ASSERT(offsetof(Settings, general.offlineVersus) == block::kOfflineVersusOffset,
                     tm_settings_offline_versus_matches_block_layout);
    TM_STATIC_ASSERT(static_cast<u32>(kSettingsMagic) == static_cast<u32>(block::kSettingsMagic), tm_settings_magic_matches_block_layout);
    TM_STATIC_ASSERT(static_cast<u32>(kSettingsVersion) == static_cast<u32>(block::kSettingsVersion), tm_settings_version_matches_block_layout);
    TM_STATIC_ASSERT(sizeof(Settings) == block::kSettingsSize, tm_settings_size_matches_block_layout);
    TM_STATIC_ASSERT(offsetof(Settings, controls.dpadLeft) == 27, tm_settings_dpad_left_at_27);
    TM_STATIC_ASSERT(offsetof(Settings, controls.dpadRight) == 28, tm_settings_dpad_right_at_28);
    TM_STATIC_ASSERT(offsetof(Settings, controls.rewindButton) == 29, tm_settings_decrement_at_29);
    TM_STATIC_ASSERT(offsetof(Settings, controls.dpadDown) == 31, tm_settings_dpad_down_at_31);
    TM_STATIC_ASSERT(offsetof(Settings, controls.allowCodeMenu) == 32, tm_settings_allow_code_menu_at_32);
    TM_STATIC_ASSERT(offsetof(Settings, controls.menuStyle) == 33, tm_settings_menu_style_at_33);
    TM_STATIC_ASSERT(offsetof(Settings, controls.skipReadyGo) == 34, tm_settings_skip_ready_go_at_34);
    TM_STATIC_ASSERT(offsetof(Settings, controls.replayTakeover) == block::kReplayTakeoverOffset,
                     tm_settings_replay_takeover_at_35);
    TM_STATIC_ASSERT(offsetof(Settings, controls.hideShortReplays) == block::kHideShortReplaysOffset,
                     tm_settings_hide_short_replays_at_38);
    TM_STATIC_ASSERT(offsetof(Settings, controls.snapbackFilter) == 39, tm_settings_snapback_filter_at_39);
    TM_STATIC_ASSERT(offsetof(Settings, cpu) == 120, tm_settings_cpu_at_120);
    TM_STATIC_ASSERT(offsetof(Settings, recording.randomPercent) == 184, tm_settings_random_percent_at_184);
    TM_STATIC_ASSERT(offsetof(Settings, recording.hmnMode) == 186, tm_settings_recording_modes_at_186);
    TM_STATIC_ASSERT(offsetof(Settings, recording.manageCopyTo) == 210, tm_settings_recording_last_at_210);
    TM_STATIC_ASSERT(offsetof(Settings, recording.startOnFirstInput) == 211, tm_settings_recording_start_on_input_at_211);
    TM_STATIC_ASSERT(offsetof(Settings, recording.hmnChanceExt) == 212, tm_settings_recording_hmn_chance_ext_at_212);
    TM_STATIC_ASSERT(offsetof(Settings, recording.cpuChanceExt) == 218, tm_settings_recording_cpu_chance_ext_at_218);
    TM_STATIC_ASSERT(offsetof(Settings, recording.respawnAutoDrop) == 224, tm_settings_respawn_auto_drop_at_224);
    TM_STATIC_ASSERT(offsetof(Settings, overlay) == 248, tm_settings_overlay_at_248);
    TM_STATIC_ASSERT(offsetof(Settings, techInvis) == 288, tm_settings_tech_invis_at_288);
    TM_STATIC_ASSERT(offsetof(Settings, characterRng) == 292, tm_settings_character_rng_at_292);
    TM_STATIC_ASSERT(offsetof(Settings, cpuTables) == 296, tm_settings_cpu_tables_at_296);
    TM_STATIC_ASSERT(offsetof(Settings, stageOptions) == 400, tm_settings_stage_options_at_400);
    TM_STATIC_ASSERT(offsetof(Settings, stageOptions.wolfFlashGuide) == 404, tm_settings_wolf_flash_at_404);
    TM_STATIC_ASSERT(offsetof(Settings, stageOptions.ledgeGrabBox) == 405, tm_settings_ledge_grab_box_at_405);
    TM_STATIC_ASSERT(offsetof(Settings, stageOptions.kirbyCopyHat) == 408, tm_settings_kirby_copy_hat_at_408);
    TM_STATIC_ASSERT(offsetof(Settings, comboTrainer) == 416, tm_settings_combo_trainer_at_416);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics) == 432, tm_settings_fighter_mechanics_at_432);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics.reservedNanaThrow) == 454, tm_settings_nana_throw_at_454);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics.olimarPikmin) == 455, tm_settings_olimar_pikmin_at_455);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics.olimarMaturity) == 456, tm_settings_olimar_maturity_at_456);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics.olimarPullAndWhistle) == 457, tm_settings_olimar_pull_at_457);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics.olimarColorMatAndMode) == 458, tm_settings_olimar_cmat_at_458);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics.olimarStartLineup) == 460, tm_settings_olimar_start_at_460);
    TM_STATIC_ASSERT(offsetof(Settings, fighterMechanics.olimarDpadPresets) == 462, tm_settings_olimar_presets_at_462);
    TM_STATIC_ASSERT(offsetof(Settings, osdPresets) == 464, tm_settings_osd_presets_at_464);
    TM_STATIC_ASSERT(offsetof(Settings, osdPresets.movementFxStyle) == 476, tm_settings_movement_fx_style_at_476);
    TM_STATIC_ASSERT(offsetof(Settings, osdPresets.rarOsd) == 477, tm_settings_rar_osd_at_477);
    TM_STATIC_ASSERT(offsetof(Settings, osdPresets.bReverseOsd) == 478, tm_settings_breverse_osd_at_478);
    TM_STATIC_ASSERT(offsetof(Settings, osdPresets.flags) == 479, tm_settings_osd_flags_at_479);
    TM_STATIC_ASSERT(offsetof(Settings, drillOsds) == 480, tm_settings_drill_osds_at_480);
    TM_STATIC_ASSERT(offsetof(Settings, inputViewerOpts) == 704, tm_settings_input_viewer_opts_at_704);
    TM_STATIC_ASSERT(offsetof(Settings, inputViewerOpts.fighterTechOverlay) == 708, tm_settings_fighter_tech_overlay_at_708);
    TM_STATIC_ASSERT(offsetof(Settings, inputViewerOpts.threatRange) == 709, tm_settings_threat_range_at_709);
    TM_STATIC_ASSERT(offsetof(Settings, inputViewerOpts.autoFade) == 710, tm_settings_auto_fade_at_710);
    TM_STATIC_ASSERT(offsetof(Settings, inputViewerOpts.threatTrigger) == 711, tm_settings_threat_trigger_at_711);
    TM_STATIC_ASSERT(offsetof(Settings, inputViewerOpts.mode) == 704, tm_settings_input_viewer_mode_at_704);
    TM_STATIC_ASSERT(offsetof(Settings, inputViewerOpts.labels) == 705, tm_settings_input_viewer_labels_at_705);
    TM_STATIC_ASSERT(offsetof(Settings, fighterKits) == 712, tm_settings_fighter_kits_at_712);
    TM_STATIC_ASSERT(offsetof(Settings, replayControls) == 728, tm_settings_replay_controls_at_728);
    TM_STATIC_ASSERT(offsetof(Settings, inputHistory) == 740, tm_settings_input_history_at_740);
    TM_STATIC_ASSERT(sizeof(Settings) == 744, tm_settings_size_unchanged);

    // Lab Menu Button's default: Start in the match opens the menu (0 keeps it
    // inside Training's pause, where Z opens it).
    enum { kDefaultStartOpensMenu = 1 };

    // The settings in the stub's block, reset to the defaults if the block
    // does not hold this layout. Valid while attached.
    Settings& settings();

    inline bool wdShortHopGraceEnabled(const Settings& s)
    {
        return (s.osdPresets.flags & kOsdFlagWdNoShGrace) == 0u;
    }

    // Binds the settings pointer to the stub's block before loadSettings().
    void bindSettings(u8* block);

    // Checks the block's header, resets it if needed, and clamps every
    // value to its option's range. Returns true if the block was reset.
    bool loadSettings(u8* block);

    // Brings fields not bound directly to a visible lab-menu row into their
    // valid ranges (called alongside ui::clampSettings after reading a file).
    void sanitizeSettings(Settings& s);

    void resetSettings();

    // Pure, UI-agnostic partial resets (no SD writes or UI callbacks).
    // Resets every valid storage::AreaId in `areaMask` and returns the
    // bitmask of areas reset (0 if none were valid).
    u32 resetSettingsAreas(u32 areaMask);
    bool resetSettingsArea(int areaId);
    // Resets all stored non-scratch options on `pageId`, or one option at
    // `(pageId, row)`, returning false if out of range or not a stored option.
    bool resetSettingsPage(int pageId);
    bool resetSettingsOption(int pageId, int row);

    // Per-side views of the percent options (human: General, CPU: CPU Options).
    u16 percentSetting(int side);
    bool lockSetting(int side);

    // Rebalances enabled weight entries in `chance[0..count)` to sum to 100 while preserving `keep`.
    void rebalanceWeights(u8* chance, int count, u32 enabled, int keep);
}
}
