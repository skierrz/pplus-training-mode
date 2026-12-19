#include "menu/mode_select.h"

#include <cstdio>
#include <gf/gf_pad_status.h>
#ifdef __MWERKS__
#include <GX/GXGeometry.h>
#include <GX/GXHardware.h>
#endif

#include "common/credits_modal.h"
#include "extra/scenario_presets_core.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/hud_layout.h"
#include "main/ui/style.h"
#include "menu/autoplay.h"
#include "menu/bests_file.h"
#include "menu/setup_browser.h"
#include "menu/game/select.h"
#include "menu/game/training.h"
#include "menu/menu_strings.h"
#include "menu/menu_ui.h"
#include "menu/quick_setup.h"
#include "menu/session.h"
#include "menu/sound.h"
#include "shared/drill_session.h"
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"
#include "shared/telemetry.h"
#include "shared/version.h"

namespace tm {
namespace menu {
namespace modeSelect {
    enum {
        kPorts = iface::kPadCount, // 0-3 GameCube, 4-7 Wii
        kStickDeadZone = 40,
        kRepeatStart = ui::style::kRepeatStart,
        kRepeatEvery = ui::style::kRepeatEvery,
        kVisibleRows = 10,
        kBHoldFrames = 14 // hold >= 14f closes Boot Menu and forwards B to Brawl's native CSS BACK gauge
    };
    static const u32 kAllButtons = 0xFFFFFFFFu;
    TM_STATIC_ASSERT(-kStickDeadZone < 0, tm_mode_select_stick_deadzone_signed);

    enum LauncherRowKind {
        kRowLab,
        kRowReplays,
        kRowScenario,
        kRowSkillDrill,
        kRowQuickSetup,
        kRowBrowser,
        kRowCredits
    };

#ifdef __MWERKS__
    struct LauncherRow {
        u8 kind;
        u8 targetId; // extra::ScenarioId (kRowScenario) or drills::DrillId (kRowSkillDrill)
        u16 strOff;
    };
#define TM_LROW(sym, name, kind, target, d0, d1, d2, cA, cB, cap) {kind, target, kMs_row_##sym}
#else
    struct LauncherRow {
        const char* name;
        u8 kind;
        u8 targetId; // extra::ScenarioId (kRowScenario) or drills::DrillId (kRowSkillDrill)
        const char* desc[3];
        const char* chipA;
        const char* chipB;
        const char* caption;
    };
#define TM_LROW(sym, name, kind, target, d0, d1, d2, cA, cB, cap) {name, kind, target, {d0, d1, d2}, cA, cB, cap}
#endif

    // Row indices referenced by section tables below (must stay 1:1 with kAllRows).
    enum {
        kIdxLab = 0,
        kIdxReplays,
        kIdxLCancel,
        kIdxWavedash,
        kIdxLedgedash,
        kIdxComboLab,
        kIdxTechchase,
        kIdxEdgeguard,
        kIdxShieldPressure,
        kIdxPowershield,
        kIdxShieldDrop,
        kIdxLedgetech,
        kIdxSlideOff,
        kIdxGrabDefense,
        kIdxMultiHitSdi,
        kIdxFloatDjc,
        kIdxCrouchCancel,
        kIdxBreakTargets,
        kIdxFootstool,
        kIdxItemTraining,
        kIdxCharTraining,
        kIdxQuickSetup,
        kIdxSavedSetups,
        kIdxCredits
    };

    static const LauncherRow kAllRows[] = {
        TM_LROW(Lab, "Training Lab", kRowLab, 0,
                "Open practice on any stage with",
                "savestates, CPU controls, frame",
                "data, hitboxes, and recordings.",
                "Free Lab", "All Tools", ""),
        TM_LROW(Replays, "Replays", kRowReplays, 0,
                "Watch saved replays in Brawl's",
                "Vault and take control of any",
                "fighter mid-match to practice.",
                "Vault & SD", "Replay Takeover", "Start: Pause Menu  -  D-Pad Left: Retry"),
        TM_LROW(LCancel, "L-Cancel", kRowSkillDrill, drills::kDrillLCancel,
                "Drill L-cancels on whiff, hit,",
                "and shield against a standing,",
                "shielding, or moving CPU.",
                "1P or Dummy", "Timing Bar", "D-Pad Left: Reset  -  Start: Drill Setup"),
        TM_LROW(Wavedash, "Wavedash", kRowSkillDrill, drills::kDrillWavedash,
                "Practice frame-1 wavedashes and",
                "platform wavelands with angle,",
                "slide, and miss timing feedback.",
                "1P Solo", "Timing Bar", "D-Pad Left: Reset  -  Start: Drill Setup"),
        TM_LROW(Ledgedash, "Ledgedash", kRowSkillDrill, drills::kDrillLedgedash,
                "Practice fast, invincible",
                "ledgedashes from either ledge",
                "and track safe frames onstage.",
                "1P Solo", "GALINT HUD", "D-Pad Left / Right: Ledge Side"),
        TM_LROW(ComboLab, "Combo Lab", kRowScenario, extra::kScenarioComboLab,
                "Practice follow-ups with random",
                "DI (Directional Influence), techs,",
                "and P+ AI recovery auto-resets.",
                "Savestates On", "Auto-Reset", "D-Pad Left / Right: Load & Save"),
        TM_LROW(Techchase, "Techchase", kRowScenario, extra::kScenarioTechchase,
                "React to random tech rolls and",
                "getup options after knockdowns.",
                "Tracks cover streak & reaction.",
                "2P Drill", "Mixup Weights", "D-Pad Up / Down: Position"),
        TM_LROW(Edgeguard, "Edgeguard", kRowScenario, extra::kScenarioEdgeguard,
                "CPU recovers from offstage with",
                "P+ AI mixups and survival DI.",
                "Resets after KO or safe land.",
                "2P Drill", "P+ Recovery AI", "D-Pad Left: Reset  -  D-Pad Right: Save Spot"),
        TM_LROW(ShieldPressure, "Shield Pressure", kRowScenario, extra::kScenarioShieldPressure,
                "Attack a shielding CPU armed",
                "with OoS counters, or defend",
                "via Offense or Defense roles.",
                "2P Drill", "Offense & Defense", "D-Pad Left: Reset  -  Start: Role"),
        TM_LROW(Powershield, "Powershield", kRowSkillDrill, drills::kDrillPowershield,
                "Practice powershielding",
                "projectiles and attacks, then",
                "punishing out of shield.",
                "Projectile CPU", "Timing Bar", "D-Pad Left: Reset  -  Start: Drill Setup"),
        TM_LROW(ShieldDrop, "Shield Drop", kRowScenario, extra::kScenarioShieldDrop,
                "Start on a side platform above",
                "the CPU to drill shield drops.",
                "Uses the floor on flat stages.",
                "Platform Stage", "2P Drill", "D-Pad Up: Cycle Platform"),
        TM_LROW(Ledgetech, "Ledgetech", kRowScenario, extra::kScenarioLedgetech,
                "Recover into the CPU's edgeguard",
                "attack to drill wall techs and",
                "consistent ledge timing.",
                "Wall Stage", "Presets", "D-Pad Left / Right: Spacing"),
        TM_LROW(SlideOff, "Slide-Off", kRowScenario, extra::kScenarioSlideOff,
                "Start near a platform edge as",
                "the CPU attacks from below.",
                "DI off the edge to act sooner.",
                "Platform Stage", "Presets", "D-Pad Left / Right: Edge Distance"),
        TM_LROW(GrabDefense, "Grab Defense", kRowScenario, extra::kScenarioGrabDefense,
                "Mash out of CPU grabs with live",
                "efficiency or drill throw DI",
                "and your own throw timings.",
                "2P Drill", "Mash & Throw DI", "D-Pad Left: Reset Rep"),
        TM_LROW(MultiHitSdi, "SDI Training", kRowScenario, extra::kScenarioMultiHitSdi,
                "Drill Smash DI (SDI) escapes and",
                "survival setups against iconic",
                "P+ combos and kill confirms.",
                "2P Drill", "Presets", "D-Pad Left: Reset Rep"),
        TM_LROW(FloatDjc, "Float & DJC", kRowSkillDrill, drills::kDrillFloatDjc,
                "Practice Peach & Ganon Floats,",
                "Mewtwo Hovers, and Double-Jump",
                "Cancels (DJC).",
                "6 Float & DJC Cast", "Free Practice", "D-Pad Left: Reset  -  Start: Drill Setup"),
        TM_LROW(CrouchCancel, "Crouch Cancel", kRowScenario, extra::kScenarioCrouchCancel,
                "Hold down through grounded",
                "pokes and punish back with",
                "fast reversals.",
                "2P Drill", "Presets", "D-Pad Left: Reset Rep"),
        TM_LROW(BreakTargets, "Break the Targets!", kRowSkillDrill, drills::kDrillBreakTargets,
                "Break targets across the stage",
                "for x1-x8 chains in Timed or",
                "Infinite mode.",
                "1P Solo", "Target Chains", "Start: Mode, Camera & Restart"),
        TM_LROW(Footstool, "Footstool", kRowSkillDrill, drills::kDrillFootstool,
                "Practice footstool setups and",
                "jab-lock follow-ups on any",
                "fighter.",
                "2P Drill", "Lock Counter", "L + D-Pad Left: Reset  -  Start: Drill Setup"),
        TM_LROW(ItemTraining, "Item Training", kRowSkillDrill, drills::kDrillItemTraining,
                "Practice glide tosses, AGT,",
                "platform Z-drops, Z-catches,",
                "and item juggling with any fighter.",
                "1P or Dummy", "5 Focuses", "L + D-Pad Up: Focus - D-Pad Right: Give Item"),
        TM_LROW(CharTraining, "Character Training", kRowSkillDrill, drills::kDrillCharTraining,
                "Practice fighter-specific tech",
                "like PKT2, Bomb Recovery, Handoffs,",
                "Yoshi Armor, and Misfire Stores.",
                "21 Fighters", "19 Drills", "D-Pad Left: Reset  -  Start: Drill Setup"),
        TM_LROW(QuickSetup, "Quick Setup", kRowQuickSetup, 0,
                "Toggle common OSDs, layouts,",
                "and default lab settings before",
                "picking fighters and a stage.",
                "Saved to SD", "OSDs & Defaults", ""),
        TM_LROW(SavedSetups, "Saved Lab Setups", kRowBrowser, 0,
                "Browse saved .tmr training",
                "recordings and setups on your",
                "SD card and launch them directly.",
                "SD Card", ".tmr Setups", ""),
        TM_LROW(Credits, "Credits", kRowCredits, 0,
                "Project+ Training Mode credits,",
                "open-source libraries, and",
                "community acknowledgements.",
                "GPL-3.0", "Contributors", "")
    };
#undef TM_LROW

    // 3 Boot Menu tabs: All Modes (23 stable / 24 nightly) | Scenarios (10) | Tech & Arcade (8 stable / 9 nightly).
    static const u8 kAllModesIndices[] = {
        kIdxLab,         kIdxReplays,        kIdxComboLab,    kIdxTechchase,     kIdxEdgeguard,
        kIdxShieldPressure, kIdxLCancel,     kIdxWavedash,    kIdxLedgedash,     kIdxPowershield,
        kIdxBreakTargets, kIdxShieldDrop,  kIdxLedgetech,   kIdxSlideOff,      kIdxGrabDefense,
        kIdxMultiHitSdi, kIdxCrouchCancel,       kIdxFloatDjc,  kIdxFootstool,  kIdxItemTraining,
#if defined(TM_NIGHTLY) && TM_NIGHTLY
        kIdxCharTraining,
#endif
        kIdxQuickSetup,  kIdxSavedSetups,    kIdxCredits
    };
    static const u8 kScenariosIndices[] = {
        kIdxComboLab,  kIdxTechchase,   kIdxEdgeguard, kIdxShieldPressure, kIdxShieldDrop,
        kIdxLedgetech, kIdxSlideOff,    kIdxGrabDefense, kIdxMultiHitSdi,  kIdxCrouchCancel
    };
    static const u8 kTechArcadeIndices[] = {
        kIdxLCancel, kIdxWavedash, kIdxLedgedash, kIdxPowershield, kIdxFloatDjc, kIdxFootstool,
        kIdxItemTraining,
#if defined(TM_NIGHTLY) && TM_NIGHTLY
        kIdxCharTraining,
#endif
        kIdxBreakTargets
    };

#ifdef __MWERKS__
    struct LauncherSection {
        const u8* indices;
        int count;
    };
#define TM_LSEC(name, idx) {idx, static_cast<int>(sizeof(idx) / sizeof(idx[0]))}
#else
    struct LauncherSection {
        const char* name;
        const u8* indices;
        int count;
    };
#define TM_LSEC(name, idx) {name, idx, static_cast<int>(sizeof(idx) / sizeof(idx[0]))}
#endif

    static const LauncherSection kSections[] = {
        TM_LSEC("All Modes", kAllModesIndices),
        TM_LSEC("Scenarios", kScenariosIndices),
        TM_LSEC("Tech & Arcade", kTechArcadeIndices)
    };
#undef TM_LSEC
    enum { kSectionCount = static_cast<int>(sizeof(kSections) / sizeof(kSections[0])) };

    static const LauncherRow& rowAt(const LauncherSection& sec, int idx)
    {
        return kAllRows[sec.indices[idx]];
    }

#ifdef __MWERKS__
    static const char* rowName(const LauncherRow& r) { return menuStr(r.strOff); }
    static const char* rowDesc(const LauncherRow& r, int i) { return menuStrNth(r.strOff, static_cast<u32>(1 + i)); }
    static const char* rowChipA(const LauncherRow& r) { return menuStrNth(r.strOff, 4u); }
    static const char* rowChipB(const LauncherRow& r) { return menuStrNth(r.strOff, 5u); }
    static const char* rowCaption(const LauncherRow& r) { return menuStrNth(r.strOff, 6u); }
    static const char* sectionName(int page) { return menuStrNth(kMs_sections, static_cast<u32>(page)); }
#else
    static const char* rowName(const LauncherRow& r) { return r.name; }
    static const char* rowDesc(const LauncherRow& r, int i) { return r.desc[i]; }
    static const char* rowChipA(const LauncherRow& r) { return r.chipA; }
    static const char* rowChipB(const LauncherRow& r) { return r.chipB; }
    static const char* rowCaption(const LauncherRow& r) { return r.caption; }
    static const char* sectionName(int page) { return kSections[page].name; }
#endif

    using namespace ui::style;

    // ---- Boot menu palette (shared Direction A smoked charcoal tokens from style.h) ----
    static const gfx::Rgba kBackdropDim = kLabBackdropDim;
    static const gfx::Rgba kBannerTopCol = kLabTealTop;
    static const gfx::Rgba kBannerBotCol = kLabTealBot;
    static const gfx::Rgba kBannerSheen = kLabTealSheen;
    static const gfx::Rgba kBannerInk = kLabActiveTabText;
    static const gfx::Rgba kRowFillTop = kLabRowSlateTop;
    static const gfx::Rgba kRowFillBot = kLabRowSlateBot;
    static const gfx::Rgba kRowEdge = kLabRowEdge;
    static const gfx::Rgba kCardFillTop = kLabCardTop;
    static const gfx::Rgba kCardFillBot = kLabCardBot;
    static const gfx::Rgba kCardBorderIn = kLabCardBorderIn;
    static const gfx::Rgba kCardTitle = kLabWhiteText;
    static const gfx::Rgba kCardBody = kLabDescText;
    static const gfx::Rgba kCardMuted = kLabMutedText;
    static const gfx::Rgba kBadgeImportTop = kLabBadgeImportTop;
    static const gfx::Rgba kBadgeImportBot = kLabBadgeImportBot;
    static const gfx::Rgba kBadgeOsdTop = kLabBadgeOsdTop;
    static const gfx::Rgba kBadgeOsdBot = kLabBadgeOsdBot;

    // ---- Boot menu geometry (640x480 2D space; Golden Ratio Option G1: 220:324 in 36..604) ----
    static const float kSlantTan = 0.445f; // ~24 deg stock P+ slant
    static const float kBannerTop = 26.0f;
    static const float kBannerBottom = 60.0f; // H = kFibBandH (34 = F9)
    static const float kBannerRuleH = kFibHair;
    static const float kBannerLeftTop = 166.0f;
    static const float kBannerLeftBot = 151.0f;
    static const float kBannerRightTop = 604.0f;
    static const float kBannerRightBot = 589.0f;
    static const float kBannerTitleX = 190.0f;
    static const float kBannerTitleCap = kTypeBody;
    static const float kBannerPillLeftX = 330.0f;
    static const float kBannerPillW = 22.0f;
    static const float kBannerPillH = 18.0f;
    static const float kBannerPillCap = kTypeMeta;
    static const float kBannerSecSlotL = 356.0f;
    static const float kBannerSecSlotR = 524.0f;
    static const float kBannerSecCap = kTypeMeta;
    static const float kBannerPillRightX = 528.0f;

    static const float kColLeft = 36.0f;
    static const float kColBarRight = 256.0f;   // W = 220
    static const float kColScrollLeft = 259.0f; // 3 px (F4) gap from bar
    static const float kColScrollW = kFibGap;   // 8 px (F6) track (259..267)
    static const float kColRight = 267.0f;
    static const float kColTop = 94.0f;
    static const float kColRowH = 26.0f;
    static const float kColPitch = 31.0f;       // kColRowH (26) + kFibTight (5)
    static const float kColTextX = 58.0f;       // clears red cursor triangle cleanly (04-mockup)

    static const float kCardLeft = 280.0f;      // 13 px (F7) gutter from scrollbar (267..280)
    static const float kCardRight = 604.0f;     // W = 324 (324 / 220 = 1.473)
    static const float kCardTop = 94.0f;
    static const float kCardBottom = 399.0f;    // flush with 10-row list bottom (94 + 9*31 + 26)
    static const float kCardBorder = kLabBorder;
    static const float kCardPadX = 16.0f;       // border (3) + kFibPad (13) -> contentW = 292
    static const float kCardTitleCap = kTypeHeading;
    static const float kCardBodyCap = kTypeBody;
    static const float kCardMetaCap = kTypeMeta;
    static const float kCardChipCap = kTypeMeta;

    static const float kStripTop = 422.0f;
    static const float kStripH = 58.0f;         // background extends to bottom; content inside 422..456 (SMPTE)
    static const float kStripCenterY = 439.0f;  // centered in 422..456 (H = 34 = F9)
    static const float kBadgeH = 18.0f;
    static const float kBadgeCap = kTypeMeta;
    static const float kBadgeLabelCap = kTypeMeta;

    struct Raw {
        u32 held;
        u32 pressed;
        u32 type;
        s8 stickX, stickY;
        bool connected;
    };

#if TM_TEST_TELEMETRY
    enum {
        kTestMagic = 0x544D4D4E // "TMMN"
    };

    // Fixed layout: tests write a MatchSetup and set `request` to 1 to start
    // that Training match directly from the character select (no menu row or
    // controller binding).
    struct TestBlock {
        u32 magic;          // 0x00 kTestMagic
        u32 request;        // 0x04 1 = start match; cleared to 0 when handled
        u32 result;         // 0x08 0 = none, 1 = started, 2 = refused
        u8 p1Kind;          // 0x0C gmCharacterKind (default Mario 0x00)
        u8 p1Icon;          // 0x0D CSS icon id (default Mario 0x00)
        u8 cpuKind;         // 0x0E gmCharacterKind (default Fox 0x07)
        u8 cpuIcon;         // 0x0F CSS icon id (default Fox 0x07)
        u16 stage;          // 0x10 srStageKind (default Final Destination 0x02)
        u8 port;            // 0x12 controller port 0-7 (default 0)
        u8 drill;           // 0x13 optional DrillId (0 = none; != 0 loads XDRL; 0xFF = idle XDRL)
        u8 pendingScenario; // 0x14 optional ScenarioId (0 = none; != 0 loads XSCN; 0xFF = idle XSCN)
        u8 reserved[3];     // 0x15..0x17
    };
    static TestBlock s_test;
#endif

    static Raw s_sys[kPorts];
    static u32 s_releaseMask[kPorts];  // buttons hidden until released
    static bool s_stickWait[kPorts];   // sticks hidden until back to neutral
    static bool s_waitRelease[kPorts]; // each port must go neutral before acting
    static bool s_open = false;
    static bool s_starting = false;   // a recording match is being started
    static bool s_rebuilding = false; // the character select is being built again
    static u8 s_bHold = 0;            // frames back button held on Boot Menu root
    static common::CreditsModalState s_credits;
    static int s_owner = 0;
    static int s_page = 0;
    static int s_row = 0;
    static int s_scroll = 0;
    static int s_tabRow[kSectionCount];
    static Repeat s_repeat[2];
    static bool s_fresh = false; // no presses on the first capture after attach

    // Budgeted 20-byte boot menu motion state (<= 24 B): 9f open + 6f stagger,
    // 5f non-blocking exit -> 6f CSS pill settle, chase60 cursor & scroll, 7f L/R slide.
    struct ListAnim {
        ModalAnim list;
        float slideX;
        u8 openTick;
        u8 closeTick;
        u8 pillTick;
        u8 modalExitTick;
    };
    static ListAnim s_anim;

    static u32 activeType()
    {
        return (s_owner >= 0 && s_owner < kPorts && s_sys[s_owner].connected)
                   ? s_sys[s_owner].type
                   : static_cast<u32>(gfPadType::GCC);
    }

    static const LauncherSection& currentSection()
    {
        return kSections[s_page];
    }

    static const LauncherRow& current()
    {
        return rowAt(currentSection(), s_row);
    }

    static bool stickNeutral(const gfPadStatus& pad)
    {
        int v[4] = {pad.m_stickX, pad.m_stickY, pad.m_subStickX, pad.m_subStickY};
        for (int i = 0; i < 4; i++)
        {
            if (v[i] > kStickDeadZone || v[i] < -kStickDeadZone)
            {
                return false;
            }
        }
        return true;
    }

    // Removes `mask` from every button word of the record, so neither the
    // buttons nor their edges reach whatever reads it next.
    static void hide(gfPadStatus& pad, u32 mask, bool sticks)
    {
        if (mask != 0)
        {
            pad.m_buttonsCurrentFrame.bits &= ~mask;
            pad.m_buttonsCurrentFrame2.bits &= ~mask;
            pad.m_buttonsHeld.bits &= ~mask;
            pad.m_buttonsPressedThisFrame.bits &= ~mask;
            pad.m_buttonsReleasedThisFrame.bits &= ~mask;
            pad.m_buttonsPressedThisFrame2.bits &= ~mask;
            if (mask & game::kPadL)
            {
                pad.m_lTriggerAnalog = 0;
            }
            if (mask & game::kPadR)
            {
                pad.m_rTriggerAnalog = 0;
            }
        }
        if (sticks)
        {
            pad.m_stickX = 0;
            pad.m_stickY = 0;
            pad.m_subStickX = 0;
            pad.m_subStickY = 0;
        }
    }

    static void keepRowVisible()
    {
        const int count = currentSection().count;
        if (count <= kVisibleRows)
        {
            s_scroll = 0;
            return;
        }
        int maxScroll = count - kVisibleRows;
        if (s_row - s_scroll < kScrollMargin)
        {
            s_scroll = s_row - kScrollMargin;
        }
        if (s_row - s_scroll > kVisibleRows - 1 - kScrollMargin)
        {
            s_scroll = s_row - (kVisibleRows - 1 - kScrollMargin);
        }
        if (s_scroll < 0)
        {
            s_scroll = 0;
        }
        if (s_scroll > maxScroll)
        {
            s_scroll = maxScroll;
        }
    }

    static void rebuildIfNeeded()
    {
        int livePort = select::humanControllerPort();
        bool portChanged = (livePort >= 0 && s_owner >= 0 && s_owner < kPorts && livePort != s_owner);
        if (!select::needsRebuild(drills::kDrillNone) && !portChanged)
        {
            return;
        }
        const char* why = select::reopen();
        if (why != NULL)
        {
            TM_LOG("drills: character select not rebuilt: %s\n", why);
            return;
        }
        s_rebuilding = true;
        TM_LOG("drills: character select rebuilt\n");
    }

    static void remember()
    {
        session().page = static_cast<u8>(s_page);
        session().row = static_cast<u8>(s_row);
    }

    static bool rawNeutral(const Raw& in)
    {
        return in.held == 0 && in.stickX <= kStickDeadZone && in.stickX >= -kStickDeadZone
               && in.stickY <= kStickDeadZone && in.stickY >= -kStickDeadZone;
    }

    static void resetWaitRelease()
    {
        for (int i = 0; i < kPorts; i++)
        {
            s_waitRelease[i] = true;
        }
    }

    enum AutoplayState {
        kAutoplayUnread,
        kAutoplayPending,
        kAutoplayDone
    };
    static u8 s_autoplay = kAutoplayDone;
    static int s_autoplayWait = 0;

    static void open(int port, const char* how)
    {
        s_open = true;
        s_bHold = 0;
        s_owner = (port >= 0 && port < kPorts) ? port : 0;
        resetWaitRelease();
        s_page = session().page < kSectionCount ? session().page : 0;
        s_row = session().row < currentSection().count ? session().row : 0;
        s_tabRow[s_page] = s_row;
        s_scroll = 0;
        keepRowVisible();
        s_repeat[0].held = s_repeat[1].held = 0;
        s_anim.openTick = 9;
        s_anim.closeTick = 0;
        s_anim.slideX = 0.0f;
        s_anim.list.hasCursor = 0;
        s_anim.list.hasScroll = 0;
        TM_LOG("drills: list opened (%s) for port %d, row %d %s\n", how, s_owner + 1, s_row, rowName(current()));
    }

    // Whatever is held when the list goes away stays hidden from the
    // character select until it is let go.
    static void holdBackHeld()
    {
        for (int i = 0; i < kPorts; i++)
        {
            s_releaseMask[i] = s_sys[i].held;
            s_stickWait[i] = true;
        }
    }

    static void close(const char* why, bool launched)
    {
        training::setControllingPort(s_owner);
        s_open = false;
        s_bHold = 0;
        s_anim.openTick = 0;
        s_anim.closeTick = 5;
        s_anim.pillTick = 6;
        session().labChosen = 1;
        if (launched)
        {
            remember();
            if (s_page != 0 || s_row != 0 || session().lastMode != 0u || session().cardLastMode != 0u)
            {
                session().lastMode = drills::packLastMode(static_cast<u8>(s_page), static_cast<u8>(s_row));
                bests::save(session());
            }
        }
        holdBackHeld();
        TM_LOG("drills: list closed (%s)\n", why);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void selectRow(u32 type)
    {
        const LauncherRow& r = current();
        if (r.kind == kRowLab)
        {
            session().pendingScenario = 0;
            session().drill = drills::kDrillNone;
            close("Training Lab", true);
            sound(game::kSoundConfirm);
            select::refreshPill();
            rebuildIfNeeded();
            return;
        }
        if (r.kind == kRowReplays)
        {
            const char* why = training::openReplays(s_owner);
            if (why != NULL)
            {
                TM_LOG("drills: replays refused (%s)\n", why);
                sound(game::kSoundError);
                return;
            }
            session().pendingScenario = 0;
            session().drill = drills::kDrillNone;
            TM_LOG("drills: launching Vault Replays (port %d)\n", s_owner + 1);
            close("Replays", true);
            sound(game::kSoundConfirm);
            return;
        }
        if (r.kind == kRowScenario)
        {
            const char* nm = rowName(r);
            session().pendingScenario = r.targetId;
            session().drill = drills::kDrillNone;
            TM_LOG("drills: scenario %u (%s) armed\n", r.targetId, nm);
            close(nm, true);
            sound(game::kSoundConfirm);
            select::refreshPill();
            rebuildIfNeeded();
            return;
        }
        if (r.kind == kRowSkillDrill)
        {
            const char* nm = rowName(r);
            session().drill = r.targetId;
            session().pendingScenario = 0;
            session().drillRan = 0;
            TM_LOG("drills: tech practice %u (%s) armed\n", r.targetId, nm);
            close(nm, true);
            sound(game::kSoundConfirm);
            select::refreshPill();
            rebuildIfNeeded();
            return;
        }
        if (r.kind == kRowQuickSetup)
        {
            sound(game::kSoundConfirm);
            quickSetup::open(s_owner, type);
            resetWaitRelease();
            return;
        }
        if (r.kind == kRowBrowser)
        {
            sound(game::kSoundConfirm);
            setupBrowser::open(s_owner, type);
            resetWaitRelease();
            return;
        }
        if (r.kind == kRowCredits)
        {
            sound(game::kSoundConfirm);
            common::creditsModalOpen(s_credits, static_cast<u8>(type));
            resetWaitRelease();
            TM_LOG("drills: credits opened\n");
            return;
        }
        sound(game::kSoundError);
    }

    static void changePage(int delta)
    {
        s_tabRow[s_page] = s_row;
        s_page = (s_page + delta + kSectionCount) % kSectionCount;
        int saved = s_tabRow[s_page];
        int count = currentSection().count;
        s_row = (saved >= 0 && saved < count) ? saved : 0;
        s_scroll = 0;
        keepRowVisible();
        s_repeat[0].held = s_repeat[1].held = 0;
        s_anim.slideX = delta > 0 ? 12.0f : -12.0f;
        s_anim.list.hasCursor = 0;
        s_anim.list.hasScroll = 0;
        TM_LOG("drills: page %s\n", sectionName(s_page));
        if (s_row != 0)
        {
            TM_LOG("drills: row %d %s\n", s_row, rowName(current()));
        }
        sound(game::kSoundMove);
    }

    static void moveRow(int delta)
    {
        int next = s_row + delta;
        if (next < 0 || next >= currentSection().count)
        {
            return;
        }
        s_row = next;
        s_tabRow[s_page] = s_row;
        keepRowVisible();
        TM_LOG("drills: row %d %s\n", s_row, rowName(current()));
        sound(game::kSoundMove);
    }

    static void step()
    {
        for (int i = 0; i < kPorts; i++)
        {
            if (!s_sys[i].connected)
            {
                s_waitRelease[i] = true;
            }
            else if (s_waitRelease[i] && rawNeutral(s_sys[i]))
            {
                s_waitRelease[i] = false;
            }
        }
        // Any connected controller (GameCube 0-3 or Wii 4-7) may take the list
        // over when the current owner is disconnected or idle, never while the
        // owner is active.
        bool ownerActive = s_sys[s_owner].connected && !rawNeutral(s_sys[s_owner]);
        if (!ownerActive)
        {
            for (int i = 0; i < kPorts; i++)
            {
                if (i == s_owner || !s_sys[i].connected || s_waitRelease[i] || rawNeutral(s_sys[i]))
                {
                    continue;
                }
                u32 oldType = activeType();
                s_owner = i;
                training::setControllingPort(s_owner);
                s_bHold = 0;
                s_waitRelease[s_owner] = true;
                s_repeat[0].held = s_repeat[1].held = 0;
                if (s_sys[s_owner].type != oldType)
                {
                        }
                if (setupBrowser::isOpen())
                {
                    setupBrowser::setControllerType(s_sys[s_owner].type);
                }
                if (quickSetup::isOpen())
                {
                    quickSetup::setControllerType(s_sys[s_owner].type);
                }
                if (s_credits.open)
                {
                    s_credits.ctrlType = static_cast<u8>(s_sys[s_owner].type);
                }
                TM_LOG("drills: list handed to port %d\n", s_owner + 1);
                break;
            }
        }
        const Raw& in = s_sys[s_owner];
        if (setupBrowser::isOpen())
        {
            if (!setupBrowser::pendingStart() && (!in.connected || s_waitRelease[s_owner]))
            {
                return;
            }
            setupBrowser::Input bi = {in.held, in.pressed, in.stickX, in.stickY, in.type};
            setupBrowser::step(s_owner, bi, s_starting);
            if (s_starting)
            {
                session().pendingScenario = 0;
                session().drill = drills::kDrillNone;
                session().labChosen = 0;
                remember();
            }
            else if (!setupBrowser::isOpen())
            {
                s_anim.modalExitTick = 4;
                s_anim.slideX = -10.0f;
                s_bHold = 0;
                resetWaitRelease();
                }
            return;
        }
        if (quickSetup::isOpen())
        {
            if (!in.connected || s_waitRelease[s_owner])
            {
                return;
            }
            quickSetup::Input oi = {in.held, in.pressed, in.stickX, in.stickY, in.type};
            quickSetup::step(s_owner, oi);
            if (!quickSetup::isOpen())
            {
                s_anim.modalExitTick = 4;
                s_anim.slideX = -10.0f;
                s_bHold = 0;
                resetWaitRelease();
                }
            return;
        }
        if (s_credits.open)
        {
            if (!in.connected || s_waitRelease[s_owner])
            {
                return;
            }
            int snd = common::creditsModalStep(s_credits, in.held, in.pressed, in.stickY, static_cast<u8>(in.type));
            if (snd >= 0)
            {
                sound(snd);
            }
            if (!s_credits.open)
            {
                s_anim.modalExitTick = 0;
                s_bHold = 0;
                resetWaitRelease();
                    TM_LOG("drills: credits closed\n");
            }
            return;
        }
        if (!in.connected || s_waitRelease[s_owner])
        {
            s_bHold = 0;
            s_repeat[0].held = s_repeat[1].held = 0;
            return;
        }
        const game::PadMap& map = menuPadMap(in.type);
        if ((in.pressed & map.back) != 0)
        {
            s_bHold = 1;
            return;
        }
        if (s_bHold > 0)
        {
            if ((in.held & map.back) != 0)
            {
                if (s_bHold < 255)
                {
                    s_bHold++;
                }
                if (s_bHold >= kBHoldFrames)
                {
                    // Hold B on Boot Menu root: close to CSS without hiding B so Brawl's
                    // native scSelctCharacter BACK hold gauge fills cleanly to Solo.
                    u32 backMask = map.back
                                   | (in.type == gfPadType::WIIMOTE
                                          ? game::kPadWii1
                                          : (in.type == gfPadType::NUNCHUK ? game::kPadWiiB : 0u));
                    close(map.backName, false);
                    s_releaseMask[s_owner] &= ~backMask;
                    sound(game::kSoundBack);
                    rebuildIfNeeded();
                    TM_LOG("drills: hold %s -> CSS BACK hold gauge\n", map.backName);
                }
                return;
            }
            // Tap B (< kBHoldFrames, released) on Boot Menu root: cleanly close to CSS.
            close(map.backName, false);
            sound(game::kSoundBack);
            rebuildIfNeeded();
            return;
        }
        bool pagePrev = (in.pressed & map.pagePrev) != 0 && (in.held & map.pageNext) == 0;
        bool pageNext = (in.pressed & map.pageNext) != 0 && (in.held & map.pagePrev) == 0;
        if (pagePrev)
        {
            changePage(-1);
            return;
        }
        if (pageNext)
        {
            changePage(1);
            return;
        }
        bool up = (in.held & map.up) || in.stickY > kStickDeadZone;
        bool down = (in.held & map.down) || in.stickY < -kStickDeadZone;
        int moveUp = stepRepeat(s_repeat[0], up && !down);
        int moveDown = stepRepeat(s_repeat[1], down && !up);
        if (moveUp)
        {
            moveRow(-1);
        }
        if (moveDown)
        {
            moveRow(1);
        }
        if (in.pressed & map.confirm)
        {
            selectRow(in.type);
        }
    }

    static void checkReopen()
    {
        if (!training::selectRunning())
        {
            return;
        }
        for (int i = 0; i < kPorts; i++)
        {
            if (!s_sys[i].connected)
            {
                continue;
            }
            const game::PadMap& map = menuPadMap(s_sys[i].type);
            if (menuReopenPressed(map, s_sys[i].held, s_sys[i].pressed))
            {
                open(i, map.reopenName);
                holdBackHeld();
                sound(game::kSoundOpen);
                return;
            }
        }
    }

    static void capture(const gfPadStatus* pads)
    {
        for (int i = 0; i < kPorts; i++)
        {
            bool connected = game::padConnected(i, pads[i]);
            u32 type = connected ? static_cast<u32>(pads[i].m_controllerType) : 0;
            bool same = connected && s_sys[i].connected && type == s_sys[i].type;
            u32 held = connected ? pads[i].m_buttonsCurrentFrame.bits : 0;
            s_sys[i].pressed = (s_fresh || !same) ? 0 : held & ~s_sys[i].held;
            s_sys[i].held = held;
            s_sys[i].type = type;
            s_sys[i].stickX = connected ? pads[i].m_stickX : 0;
            s_sys[i].stickY = connected ? pads[i].m_stickY : 0;
            s_sys[i].connected = connected;
            if (!same)
            {
                s_waitRelease[i] = true;
                s_releaseMask[i] = 0;
                if (i == s_owner)
                {
                            if (setupBrowser::isOpen())
                    {
                        setupBrowser::setControllerType(type);
                    }
                    if (quickSetup::isOpen())
                    {
                        quickSetup::setControllerType(type);
                    }
                    if (s_credits.open)
                    {
                        s_credits.ctrlType = static_cast<u8>(type);
                    }
                }
            }
        }
        s_fresh = false;
    }

    static void applyHiding(gfPadStatus* pads)
    {
        bool all = s_open || s_starting || s_rebuilding;
        for (int i = 0; i < kPorts; i++)
        {
            if (all)
            {
                hide(pads[i], kAllButtons, true);
            }
            else
            {
                hide(pads[i], s_releaseMask[i], s_stickWait[i]);
            }
        }
    }

#if TM_TEST_TELEMETRY
    static void handleTestRequest()
    {
        if (s_test.request != 1 || s_starting || s_rebuilding)
        {
            return;
        }
        s_test.request = 0;
        training::MatchSetup setup = {s_test.p1Kind, s_test.p1Icon, s_test.cpuKind, s_test.cpuIcon, s_test.stage};
        const char* why = training::startMatch(setup, s_test.port);
        if (why != NULL)
        {
            s_test.result = 2;
            TM_LOG("drills: test start refused: %s\n", why);
            return;
        }
        s_test.result = 1;
        s_starting = true;
        session().pendingScenario = s_test.pendingScenario;
        session().drill = s_test.drill;
        s_test.pendingScenario = 0;
        s_test.drill = 0;
        session().labChosen = 0;
        session().drillsStarted++;
        if (s_open)
        {
            remember();
        }
        TM_LOG("drills: starting test match (p1 %u, cpu %u, stage %#x, start %u)\n", setup.p1Kind, setup.cpuKind,
               setup.stage, session().drillsStarted);
    }
#endif

    static void stepAutoplay()
    {
        if (s_autoplay == kAutoplayUnread)
        {
            char path[autoplay::kAutoplayPathCap];
            s_autoplay = autoplay::read(path) ? kAutoplayPending : kAutoplayDone;
            s_autoplayWait = 0;
            if (s_autoplay == kAutoplayDone)
            {
                return;
            }
            TM_LOG("drills: auto-play requested (%s)\n", path);
        }
        int port = training::controllingPort();
        const char* why = training::openReplays(port >= 0 ? port : 0);
        if (why != NULL)
        {
            if (++s_autoplayWait > 600)
            {
                TM_LOG("drills: auto-play gave up (%s)\n", why);
                s_autoplay = kAutoplayDone;
            }
            return;
        }
        s_autoplay = kAutoplayDone;
        session().pendingScenario = 0;
        session().drill = drills::kDrillNone;
        TM_LOG("drills: auto-play opens Replays\n");
        if (s_open)
        {
            close("Replays (auto-play)", false);
        }
    }

    void onPads(u32 phase, gfPadStatus* pads)
    {
        if (phase == iface::kPadsSystem)
        {
            capture(pads);
            for (int i = 0; i < kPorts; i++)
            {
                s_releaseMask[i] &= s_sys[i].held;
                if (s_stickWait[i] && (!s_sys[i].connected || stickNeutral(pads[i])))
                {
                    s_stickWait[i] = false;
                }
            }
#if TM_TEST_TELEMETRY
            handleTestRequest();
#endif
            if (s_autoplay != kAutoplayDone && !s_starting && !s_rebuilding)
            {
                stepAutoplay();
            }
            if (s_open && !s_starting)
            {
                step();
            }
            else if (!s_starting && !s_rebuilding)
            {
                checkReopen();
            }
        }
        applyHiding(pads);
    }

    // ---- Boot menu drawing helpers ----

    static void drawBanner(u32 type)
    {
        float bRightTop = cx(kBannerRightTop);
        float slantPx = bRightTop - cx(kBannerRightBot);

        // Crisp dark outline + emerald-teal slanted ribbon seated right of CSS BACK & TRAINING.
        drawSlantBar(kBannerLeftBot - 2.0f, kBannerRightTop + 2.0f, kBannerTop - 2.0f,
                     (kBannerBottom - kBannerTop) + 4.0f, false, kBannerTopCol, kBannerBotCol, kLabBorderColor);
        float shLeft = cx(kBannerLeftTop + 1.0f);
        float shRight = cx(kBannerRightTop - 1.0f);
        drawSlantGradV(shLeft, shLeft - w(0.9f), shRight, shRight - w(0.9f), kBannerTop, kBannerTop + 2.0f,
                       kBannerSheen, kBannerSheen);
        drawDiagStripes(bRightTop - w(12.0f), kBannerTop, kBannerBottom, slantPx, w(5.0f), w(4.0f), kLabStripeCol);

        float midY = (kBannerTop + kBannerBottom) * 0.5f;
        float titleScale = displayScaleForCap(kBannerTitleCap);
        float titleMaxW = w(114.0f);
        float titleW = gfx::displayTextWidth("Training Mode", titleScale);
        float titleSx = titleW > titleMaxW && titleW > 0.0f ? titleScale * titleMaxW / titleW : titleScale;
        gfx::displayText(cx(kBannerTitleX), displayYForCap(midY - kBannerTitleCap * 0.5f, titleScale), "Training Mode",
                         kBannerInk, kBannerInk, titleSx, titleScale, 0.0f, 0);

        float pillW = gw(kBannerPillW);
        float lPillX = cx(kBannerPillLeftX);
        float rPillX = cx(kBannerPillRightX + kBannerPillW) - pillW;
        drawHeaderShoulderPills(lPillX, rPillX, midY, pillW, kBannerPillH, type);

        const char* secName = sectionName(s_page);
        char secCount[8];
        snprintf(secCount, sizeof(secCount), "(%d/%d)", s_page + 1, kSectionCount);
        float secScale = displayScaleForCap(kBannerSecCap);
        float cntScale = scaleForCap(kTypeMeta);
        float secW = gfx::displayTextWidth(secName, secScale);
        float cntW = gfx::textWidth(secCount, cntScale);
        float gapPx = w(kFibPad);
        float totalW = secW + gapPx + cntW;
        float slotL = lPillX + pillW + gw(4.0f);
        float slotR = rPillX - gw(4.0f);
        float slotCenter = (slotL + slotR) * 0.5f;
        float slotLimit = slotR - slotL;
        float availText = slotLimit - gapPx;
        float textSum = secW + cntW;
        float ratio = totalW > slotLimit && textSum > 0.0f ? availText / textSum : 1.0f;
        float drawSecW = secW * ratio;
        float drawCntW = cntW * ratio;
        float startX = slotCenter - (drawSecW + gapPx + drawCntW) * 0.5f;
        gfx::displayText(startX, displayYForCap(midY - kBannerSecCap * 0.5f, secScale), secName, kBannerInk,
                         kBannerInk, secScale * ratio, secScale, 0.0f, 0);
        gfx::text(startX + drawSecW + gapPx, textYForCap(midY - kTypeMeta * 0.5f, cntScale), secCount, kBannerInk,
                  cntScale * ratio, cntScale);

        // Version mark right-aligned in the dark band directly above the details card.
        float verScale = scaleForCap(kTypeMicro);
        float verW = boldWidth(TM_VERSION_MARK, verScale);
        boldText(cx(kCardRight) - verW, textYForCap(70.0f, verScale), TM_VERSION_MARK, kCardMuted, verScale, verScale);
    }

    struct LeftColCtx {
        const LauncherSection* sec;
        float textX;
        float textMaxW;
        float scale;
        float capOffset;
        float slidePx;
    };

    static void drawLeftColLabels(int drawStart, int drawEnd, float drawScrollY, const float* rowOffPx, int passMode,
                                  float lensTop, float lensBot, void* rawCtx)
    {
        const LeftColCtx& c = *static_cast<const LeftColCtx*>(rawCtx);
        const float lastRowTop = kColTop + static_cast<float>(kVisibleRows - 1) * kColPitch;
        for (int idx = drawStart; idx < drawEnd; idx++)
        {
            float y = kColTop + static_cast<float>(idx) * kColPitch - drawScrollY;
            if (passMode == 2 && (y + kColRowH <= lensTop || y >= lensBot))
            {
                continue;
            }
            float edgeA = 1.0f;
            if (passMode != 2)
            {
                float over = (y < kColTop) ? (kColTop - y) : (y > lastRowTop ? (y - lastRowTop) : 0.0f);
                if (over > 0.0f)
                {
                    float t = 1.0f - over / kColPitch;
                    edgeA = t > 0.0f ? (t * t) : 0.0f;
                }
                if (edgeA <= 0.01f)
                {
                    continue;
                }
            }
            bool selected = passMode == 2 ? true : (passMode == 0 && idx == s_row);
            float rxOff = (passMode == 2 && s_anim.openTick == 0) ? c.slidePx : rowOffPx[idx - drawStart];
            const LauncherRow& r = rowAt(*c.sec, idx);
            if (passMode != 2 && r.kind == kRowQuickSetup && idx > 0)
            {
                float divY = snapPx(y - 3.5f);
                if (divY >= kColTop && divY < kCardBottom)
                {
                    gfx::fillRect(cx(kColLeft + 8.0f) + rxOff, divY, w((kColBarRight - kColLeft) - 18.0f), kFibHair,
                                  scaleAlpha(kRowEdge, edgeA));
                }
            }
            gfx::Rgba col = selected ? kLabGoldInk : scaleAlpha(kText, edgeA);
            drawFitText(c.textX + rxOff, textYForCap(y + c.capOffset, c.scale), rowName(r), col, c.scale, c.textMaxW);
        }
    }

    static void drawLeftColumn()
    {
        static const SlideListGeom kListGeom = {
            kVisibleRows, kColLeft, kColBarRight, kColTop, kColRowH, kColPitch, 8.0f,
            kColLeft - 2.0f, kColTop, kColScrollLeft - 1.0f, kCardBottom, kColScrollLeft
        };
        const LauncherSection& sec = currentSection();
        float textX = cx(kColTextX);
        LeftColCtx ctx = {
            &sec, textX, cx(kColBarRight - 30.0f) - textX, scaleForCap(kRowCap), (kColRowH - kRowCap) * 0.5f,
            w(s_anim.slideX)
        };
        SlideListDyn dyn = {
            sec.count, s_row, s_scroll, 0.0f, 0.0f, kColBarRight - 8.0f, 1.0f, s_anim.slideX, s_anim.openTick,
            &s_anim.list
        };
        drawSlidingList(kListGeom, dyn, drawLeftColLabels, &ctx);
    }

    static void formatBest(char* out, u32 cap, u32 val)
    {
        if (val == 0)
        {
            snprintf(out, cap, "--");
        }
        else
        {
            snprintf(out, cap, "%u", static_cast<unsigned>(val));
        }
    }

    static void drawDetailsCard(u32 type)
    {
        float left = cx(kCardLeft);
        float right = cx(kCardRight);
        float width = right - left;
        float height = kCardBottom - kCardTop;
        float b = kCardBorder;
        float bx = w(b);

        // Smoked charcoal translucent card with unified 3 px (F4) dark outer frame + 2 px (F3) subtle inner hairline.
        drawFrameBorder(kCardLeft, kCardRight, kCardTop, kCardBottom, b, kLabBorderColor);
        float il = left + bx;
        float iw = width - 2.0f * bx;
        float it = kCardTop + b;
        float ih = height - 2.0f * b;
        gfx::fillGradV(il, it, iw, ih, kCardFillTop, kCardFillBot);
        gfx::fillRect(il, it, iw, kFibHair, kCardBorderIn);
        gfx::fillRect(il, kCardBottom - b - kFibHair, iw, kFibHair, kLabBevelDark);

        const LauncherRow& row = current();
        const char* rName = rowName(row);
        float contentX = cx(kCardLeft + kCardPadX);
        float contentW = w((kCardRight - kCardLeft) - 2.0f * kCardPadX);

        float titleCap = kCardTitleCap;
        float titleScale = displayScaleForCap(titleCap);
        float tw = gfx::displayTextWidth(rName, titleScale);
        float tsx = titleScale;
        if (tw > contentW && tw > 0.0f)
        {
            float ratio = contentW / tw;
            if (ratio < 0.88f)
            {
                float uniform = ratio / 0.88f;
                titleCap *= uniform;
                titleScale *= uniform;
                tsx = titleScale * 0.88f;
            }
            else
            {
                tsx = titleScale * ratio;
            }
        }
        gfx::displayText(contentX, displayYForCap(114.0f + (kCardTitleCap - titleCap) * 0.5f, titleScale), rName,
                         kLabTitleTop, kLabTitleBot, tsx, titleScale, 1.2f, kLabTitleEdge);

        gfx::fillRect(contentX, 138.0f, contentW, kFibHair, kRowEdge);

        float bodyScale = scaleForCap(kCardBodyCap);
        for (int i = 0; i < 3; i++)
        {
            const char* line = rowDesc(row, i);
            if (line == NULL || line[0] == '\0')
            {
                continue;
            }
            drawFitText(contentX, textYForCap(154.0f + i * 20.0f, bodyScale), line, kCardBody, bodyScale, contentW);
        }

        // Clean flat SETUP metadata text (zero clickable-looking pill boxes).
        float metaScale = scaleForCap(kCardMetaCap);
        gfx::text(contentX, textYForCap(234.0f, metaScale), "Setup", kCardMuted, metaScale);

        float chipScale = scaleForCap(kCardChipCap);
        const char* chipA = rowChipA(row);
        const char* chipB = rowChipB(row);
        float wA = gfx::textWidth(chipA, chipScale);
        float wB = gfx::textWidth(chipB, chipScale);
        float metaGap = w(kFibPad);
        float availMeta = contentW - metaGap;
        float textSum = wA + wB;
        float ratioM = textSum > availMeta && textSum > 0.0f ? availMeta / textSum : 1.0f;
        float msx = chipScale * ratioM;
        bool highlightChipA = (row.kind == kRowSkillDrill
                               && (row.targetId == drills::kDrillFloatDjc
                                   || row.targetId == drills::kDrillCharTraining));
        float metaY = textYForCap(252.0f, chipScale);
        gfx::text(contentX, metaY, chipA, highlightChipA ? kLabFocusGold : kCardBody, msx, chipScale);
        float sepX = contentX + wA * ratioM + metaGap * 0.5f - w(1.0f);
        gfx::fillRect(sepX, 251.0f, w(kFibHair), 11.0f, kCardMuted);
        gfx::text(contentX + wA * ratioM + metaGap, metaY, chipB, kCardBody, msx, chipScale);

        const char* caption = rowCaption(row);
        if (caption != NULL && caption[0] != '\0')
        {
            float capScale = scaleForCap(kCardChipCap);
            drawFitText(contentX, textYForCap(286.0f, capScale), caption, kCardMuted, capScale, contentW);
        }

        int bestSlot = -1;
        if (row.kind == kRowSkillDrill && row.targetId > 0)
        {
            int mapped = drills::drillBestSlot(row.targetId);
            if (mapped > 0 && mapped < drills::kBestSlots)
            {
                bestSlot = mapped;
            }
        }
        else if (row.kind == kRowScenario)
        {
            bestSlot = drills::scenarioBestSlot(static_cast<u8>(row.targetId & 0x7Fu));
        }
        if (row.kind == kRowLab)
        {
            float div1Y = 282.0f;
            gfx::fillRect(contentX, div1Y, contentW, kFibHair, kRowEdge);

            char osdBuf[16];
            bool osdOn = quickSetup::osdSummaryText(osdBuf, sizeof(osdBuf));
            u16 maxCombo = drills::getOverallBest(&session(), drills::kBestSlotMaxCombo);
            char comboBuf[16];
            formatBest(comboBuf, sizeof(comboBuf), maxCombo);

            float colSepX = contentX + contentW * 0.56f;
            float col1W = (colSepX - contentX) - w(8.0f);
            float col2X = colSepX + w(12.0f);
            float col2W = (contentX + contentW) - col2X;
            float valScale = scaleForCap(kTypeBody);
            float eyeY = textYForCap(294.0f, metaScale);
            float valY = textYForCap(309.0f, valScale);

            gfx::text(contentX, eyeY, "Lab OSDs", kCardMuted, metaScale);
            drawFitText(contentX, valY, osdBuf, osdOn ? kLabTealTop : kCardMuted, valScale, col1W);

            gfx::fillRect(colSepX, 294.0f, w(kFibHair), 28.0f, kRowEdge);

            gfx::text(col2X, eyeY, "Max Combos", kCardMuted, metaScale);
            drawFitText(col2X, valY, comboBuf, maxCombo > 0 ? kLabFocusGold : kCardMuted, valScale, col2W);

            gfx::fillRect(contentX, 334.0f, contentW, kFibHair, kRowEdge);

            if (!s_starting)
            {
                const bool isGcc = (type == gfPadType::GCC);
                const bool isSideWii = (type == gfPadType::WIIMOTE);
                drawFooterBadge(contentX, 354.0f, 16.0f, isGcc ? "Start" : "+", "Lab Menu", kBtnLight,
                                static_cast<u8>((!isGcc ? kBadgeRound : 0) | kBadgeTightGap), kCardBody);
                drawFooterBadge(contentX, 376.0f, 16.0f, isSideWii ? "- + D-Pad" : "D-Pad L/R", "Save / Load State",
                                kBtnTeal, kBadgeTightGap, kCardBody);
            }
        }
        else if (bestSlot >= 0)
        {
            u32 best = drills::unpackBestDisplayValue(bestSlot, drills::getOverallBest(&session(), bestSlot));
            char bestText[16];
            formatBest(bestText, sizeof(bestText), best);
            float divY = 330.0f;
            gfx::fillRect(contentX, divY, contentW, kFibHair, kRowEdge);
            float bScale = scaleForCap(kTypeBody);
            float textY = textYForCap(divY + kFibPad, bScale);
            const char* bestLabel = "Best Streak";
            if (row.kind == kRowSkillDrill && row.targetId == drills::kDrillBreakTargets)
            {
                bestLabel = "Personal Best";
            }
            else if (bestSlot == drills::kBestSlotMaxCombo)
            {
                bestLabel = "Max Combos";
            }
            gfx::text(contentX, textY, bestLabel, kCardBody, bScale);
            float bw = boldWidth(bestText, bScale);
            boldText(contentX + contentW - bw, textY, bestText, best > 0 ? kLabFocusGold : kCardMuted, bScale, bScale);
        }

        if (s_starting)
        {
            float startScale = scaleForCap(kRowCap);
            boldText(contentX, textYForCap(366.0f, startScale), "Starting match...", kLabFocusGold, startScale,
                     startScale);
        }
    }

    static void drawFooterStrip(u32 type)
    {
        gfx::fillGradV(0.0f, kStripTop, 640.0f, kStripH, kLabFooterTopCol, kLabFooterBotCol);
        gfx::fillRect(0.0f, kStripTop, 640.0f, 2.0f, kRowEdge);

        BtnGlyphs g = btnGlyphs(type);
        const FooterBadgeItem items[2] = {
            {g.ok, "Select", kBtnA, static_cast<u8>(kBadgeRound | kBadgeTightGap), kText},
            {g.back, "Close", kBtnB, static_cast<u8>(kBadgeRound | kBadgeTightGap), kText}
        };
        drawFooterBadges(cx(kColLeft), kStripCenterY, 16.0f, items, 2);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void draw()
    {
        float scale = scaleForCap(kRowCap);
        if (gfx::lineHeight(scale) <= 0.0f)
        {
            return;
        }
        float openA = 1.0f;
        if (s_anim.openTick > 0)
        {
            openA = 0.25f + 0.75f * easeOutCubic(static_cast<float>(10 - s_anim.openTick) / 9.0f);
        }
        if (s_anim.slideX != 0.0f)
        {
            s_anim.slideX = chase60(s_anim.slideX, 0.0f, 0.42f);
        }
        u32 type = activeType();
        gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, scaleAlpha(kBackdropDim, openA));
        drawBanner(type);
        drawLeftColumn();
        drawDetailsCard(type);
        drawFooterStrip(type);
        if (s_anim.openTick > 0)
        {
            s_anim.openTick--;
        }
        if (s_anim.modalExitTick > 0)
        {
            float mt = easeOutQuart(static_cast<float>(5 - s_anim.modalExitTick) / 4.0f);
            gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, scaleAlpha(kLabModalBackdrop, (1.0f - mt) * 0.6f));
            s_anim.modalExitTick--;
        }
    }

    static u32 preferredPadType()
    {
        if (s_owner >= 0 && s_owner < kPorts && s_sys[s_owner].connected)
        {
            return s_sys[s_owner].type;
        }
        for (int i = 0; i < 4; i++)
        {
            if (s_sys[i].connected)
            {
                return gfPadType::GCC;
            }
        }
        for (int i = 4; i < kPorts; i++)
        {
            if (s_sys[i].connected)
            {
                return s_sys[i].type;
            }
        }
        return gfPadType::GCC;
    }

    const char* reopenHint()
    {
        return menuPadMap(preferredPadType()).reopenHint;
    }

    static const char* activeModeTag()
    {
        u8 sc = static_cast<u8>(session().pendingScenario & 0x7Fu);
        if (sc > 0 && sc < extra::kScenarioCount)
        {
#ifdef __MWERKS__
            return menuStrNth(kMs_scenTags, sc);
#else
            static const char* const kScenTags[extra::kScenarioCount] = {
                "TRAINING LAB", "COMBO LAB", "TECHCHASE", "EDGEGUARD", "SHIELD PRESSURE",
                "SHIELD DROP",  "LEDGETECH", "SLIDE-OFF", "GRAB DEFENSE", "SDI TRAINING",
                "CROUCH CANCEL"
            };
            return kScenTags[sc];
#endif
        }
        u8 dr = session().drill;
        if (dr >= drills::kDrillLedgedash && dr < drills::kDrillIdCount)
        {
#ifdef __MWERKS__
            return menuStrNth(kMs_drillTags, dr);
#else
            static const char* const kDrillTags[drills::kDrillIdCount] = {
                "TRAINING LAB", "LEDGEDASH", "WAVEDASH", "L-CANCEL", "FLOAT & DJC", "POWERSHIELD",
                "", "", "", "", "", "", "", "", "", "", "",
                "BREAK THE TARGETS!", "FOOTSTOOL", "ITEM TRAINING", "CHARACTER TRAINING"
            };
            return kDrillTags[dr];
#endif
        }
#ifdef __MWERKS__
        return menuStr(kMs_scenTags);
#else
        return "TRAINING LAB";
#endif
    }

    // Direction A smoked-charcoal CSS mode pill in the dark teal band (y 58..82)
    // above the character grid (y >= 89): crisp 2px frame border, flat smoked
    // gradient, kTypeMicro (8.0 px CRT floor) badges, clamped inside 5% safe.
#pragma dont_inline on
    static void drawPending()
    {
        float scale = scaleForCap(8.5f);
        if (gfx::lineHeight(scale) <= 0.0f)
        {
            return;
        }
        const game::PadMap& map = menuPadMap(preferredPadType());
        const char* mode = activeModeTag();
        float bScale = scaleForCap(kTypeMicro);

        float modeW = boldWidth(mode, scale);
        float reopGw = gfx::textWidth(map.reopenName, bScale);
        float reopBw = reopGw + gw(8.0f);
        float modesW = boldWidth("Modes", scale);

        float padX = gw(10.0f);
        float divGap = gw(7.0f);
        float divW = gw(2.0f);
        float smGap = gw(4.0f);
        float fixedW = padX + divGap + divW + divGap + reopBw + smGap + modesW + padX;
        float rightX = 604.0f;
        float minLeftX = 172.0f; // clear of CSS BACK & TRAINING chrome and inside 5% CRT safe
        float maxModeW = (rightX - minLeftX) - fixedW;
        float modeDrawW = modeW > maxModeW && maxModeW > 1.0f ? maxModeW : modeW;
        float modeSx = modeW > modeDrawW && modeW > 0.0f ? scale * modeDrawW / modeW : scale;
        float pillW = fixedW + modeDrawW;
        float pillH = 22.0f;
        float pillDy = 0.0f;
        if (s_anim.pillTick > 0)
        {
            float pt = easeOutCubic(static_cast<float>(7 - s_anim.pillTick) / 6.0f);
            pillDy = snapPx((1.0f - pt) * -6.0f);
            s_anim.pillTick--;
        }
        float topY = 58.0f + pillDy;
        float leftX = snapPx(rightX - pillW);
        float bx = gw(kFibHair);

        // Flat Direction A smoked plate with crisp 2px border (matching panel borders).
        gfx::fillRect(leftX, topY, pillW, pillH, kLabBorderColor);
        gfx::fillGradV(leftX + bx, topY + kFibHair, pillW - 2.0f * bx, pillH - 2.0f * kFibHair,
                       kLabHeaderTop, kLabHeaderBot);
        gfx::fillRect(leftX + bx, topY + kFibHair, pillW - 2.0f * bx, kFibHair, kLabBevelLight);

        float midY = topY + pillH * 0.5f;
        float ty = textYForCap(midY - 4.25f, scale);
        float bty = textYForCap(midY - kTypeMicro * 0.5f, bScale);
        float badgeH = 14.0f;
        float badgeY = midY - badgeH * 0.5f;

        float x = leftX + padX;
        boldText(x, ty, mode, kLabFocusGold, modeSx, scale);
        x += modeDrawW + divGap;

        gfx::fillRect(x, topY + 5.0f, divW, pillH - 10.0f, kLabDivider);
        x += divW + divGap;

        drawGlossyPillBadge(x, badgeY, reopBw, badgeH, kLabBtnLightTop, kLabBtnLightBot);
        gfx::text(x + (reopBw - reopGw) * 0.5f, bty, map.reopenName, kLabBtnDarkText, bScale);
        x += reopBw + smGap;

        boldText(x, ty, "Modes", kText, scale, scale);
    }
#pragma dont_inline reset

    void onRender(u32)
    {
        setupBrowser::update();
        quickSetup::update();
        select::update();
        if (!s_open && !s_starting)
        {
            if (training::selectRunning())
            {
                gfx::setWidescreen(training::widescreen());
                gfx::begin();
                if (s_anim.closeTick > 0)
                {
                    float ct = easeOutQuart(static_cast<float>(6 - s_anim.closeTick) / 5.0f);
                    gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, scaleAlpha(kBackdropDim, 1.0f - ct));
                    s_anim.closeTick--;
                }
                drawPending();
                gfx::end();
            }
            return;
        }
        gfx::setWidescreen(training::widescreen());
        gfx::begin();
        if (setupBrowser::isOpen())
        {
            setupBrowser::draw();
        }
        else if (quickSetup::isOpen())
        {
            quickSetup::draw();
        }
        else if (common::creditsModalVisible(s_credits))
        {
            draw();
            common::creditsModalDraw(s_credits);
        }
        else
        {
            draw();
        }
        gfx::end();
    }

    void attach()
    {
        gfx::setWidescreen(training::widescreen());
        s_autoplay = kAutoplayUnread;
        s_autoplayWait = 0;
        s_open = false;
        s_starting = false;
        s_rebuilding = false;
        s_bHold = 0;
        s_fresh = true;
        memset(s_tabRow, 0, sizeof(s_tabRow));
        common::creditsModalReset(s_credits);
        memset(&s_anim, 0, sizeof(s_anim));
#if TM_TEST_TELEMETRY
        memset(&s_test, 0, sizeof(s_test));
        s_test.magic = kTestMagic;
        s_test.cpuKind = 0x07;
        s_test.cpuIcon = 0x07;
        s_test.stage = 0x02;
        TM_LOG("drills: test block at %08x\n", &s_test);
#endif
        setupBrowser::attach();
        quickSetup::attach();
        for (int i = 0; i < kPorts; i++)
        {
            s_sys[i].held = 0;
            s_sys[i].pressed = 0;
            s_sys[i].type = 0;
            s_sys[i].stickX = 0;
            s_sys[i].stickY = 0;
            s_sys[i].connected = false;
            s_releaseMask[i] = 0;
            s_stickWait[i] = false;
            s_waitRelease[i] = false;
        }
        bool fromDrill = session().drillRan != 0;
        bool fromMatch = session().matchRan != 0;
        if (fromDrill || fromMatch)
        {
            session().drill = drills::kDrillNone;
            session().pendingScenario = 0;
        }
        session().drillRan = 0;
        session().matchRan = 0;
        if (!session().labChosen || fromDrill || fromMatch)
        {
            int port = training::controllingPort();
            if (port >= 0)
            {
                open(port, "auto");
            }
            else
            {
                TM_LOG("drills: list stays closed (no controlling pad)\n");
            }
        }
        else
        {
            TM_LOG("drills: list stays closed (Training Lab chosen)\n");
        }
        select::attach(drills::kDrillNone);
    }

    void detach()
    {
        int code = training::exitCode();
        select::detach(code == 1 && !s_starting);
        if (!s_starting && code == 0)
        {
            session().labChosen = 0;
            session().drill = drills::kDrillNone;
            session().pendingScenario = 0;
            session().matchRan = 0;
        }
        quickSetup::detach();
        setupBrowser::detach();
        bests::detach();
        common::creditsModalReset(s_credits);
        TM_LOG("drills: detached, exit code %d\n", code);
        s_open = false;
        s_starting = false;
        s_rebuilding = false;
        s_bHold = 0;
    }
}
}
}
