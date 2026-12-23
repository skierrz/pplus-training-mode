// CI Guardrail #2 (total Settings clamp exhaustiveness), inactive curated-mode
// seam unit tests (scope-aware Reset Page, fighterSwap cast filter), and
// adversarial host fuzzing (high-latency SD, binary parsers, CuratedIsolation
// state-machine fuzzing, 4-controller chord fuzzing, and NaN/Inf math fuzzing).
#include <gf/gf_memory_pool.h>
#include <math.h>
#include <string.h>

#include "extra/break_targets_core.h"
#include "extra/curated_isolation_core.h"
#include "extra/di_picker_core.h"
#include "extra/fighter_swap_core.h"
#include "extra/hitbox_heatmap_core.h"
#include "extra/lz77_ascii.h"
#include "extra/stage_geom_math.h"
#include "extra/ui_assets_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/fixtures.h"
#include "host/test.h"
#include "main/game/pad_inmatch.h"
#include "main/savestate/settings.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/info_display.h"
#include "main/ui/lab_menu.h"
#include "main/ui/menu.h"
#include "main/ui/osd_place.h"
#include "main/ui/pages/pages.h"
#include "menu/bests_file.h"
#include "menu/quick_setup.h"
#include "menu/session.h"
#include "shared/brres_dict.h"
#include "shared/game/menu_sound.h"
#include "shared/drill_session.h"
#include "shared/game/heap.h"

namespace guardrails_unit {
using namespace tm;
using main::Settings;

namespace {
    u32 xorshift32(u32& st)
    {
        st ^= st << 13;
        st ^= st >> 17;
        st ^= st << 5;
        return st;
    }

    float makeBitsFloat(u32 bits)
    {
        float f = 0.0f;
        memcpy(&f, &bits, sizeof(f));
        return f;
    }

    bool hideGameSpeedAndStaling(u8 pageId, const ui::Option& o)
    {
        if (pageId != ui::pages::P_GENERAL)
        {
            return false;
        }
        return o.offset == static_cast<u16>(offsetof(Settings, general.gameSpeed))
               || o.offset == static_cast<u16>(offsetof(Settings, general.moveStaling));
    }

    bool allowOnlyHoverSix(int slot, u8 gmKind)
    {
        (void)slot;
        return gmKind == 0x0D || gmKind == 0x33 || gmKind == 0x16 || gmKind == 0x05 || gmKind == 0x0B
               || gmKind == 0x1B;
    }

    bool allowOnlySnakeP1(int slot, u8 gmKind)
    {
        return slot != 0 || gmKind == 0x2A;
    }

    bool allowNobody(int, u8)
    {
        return false;
    }
}

// Guardrail #2: Total Settings clamp exhaustiveness across all 19 areas.
TEST(guardrails, total_settings_clamp_exhaustiveness_across_all_19_areas)
{
    static const u8 kFills[] = {0xFFu, 0xFEu, 0x80u, 0x7Fu, 0x55u, 0x00u};
    u8* block = host::fakes::block();
    for (u32 fi = 0; fi < sizeof(kFills) / sizeof(kFills[0]); fi++)
    {
        memset(block, kFills[fi], sizeof(Settings));
        Settings* sp = reinterpret_cast<Settings*>(block);
        sp->magic = main::kSettingsMagic;
        sp->version = main::kSettingsVersion;
        sp->size = sizeof(Settings);
        main::bindSettings(block);
        ui::clampSettings();
        main::sanitizeSettings(main::settings());

        const Settings& s = main::settings();
        // Area 1: General
        CHECK(s.general.playerPercent <= 999u);
        CHECK(s.general.lockPlayerPercent <= 1u);
        CHECK(s.general.frameAdvance <= 1u);
        CHECK(s.general.ledgeHud <= 1u);
        CHECK(s.general.ledgeMaxFrames >= 30u && s.general.ledgeMaxFrames <= 64u);
        CHECK(s.general.ledgeGalint <= 1u);
        CHECK(s.general.ledgePanel <= 1u);
        CHECK(s.general.cameraMode <= 3u);
        CHECK(s.general.gameSpeed <= 5u);
        CHECK(s.general.moveStaling <= 1u);
        CHECK(s.general.diDisplay <= 1u);
        CHECK(s.general.playerInfiniteShields <= 2u);
        CHECK(s.general.offlineVersus <= 1u);
        CHECK(s.general.frameMeter < main::kFrameMeterModeCount);
        CHECK(s.general.comboCounter < main::kComboCounterModeCount);

        // Area 2: Controls
        CHECK(s.controls.advanceButton < main::kAdvanceButtonCount);
        CHECK(s.controls.advanceDelay >= 1u && s.controls.advanceDelay <= 60u);
        CHECK(s.controls.startOpensMenu <= 1u);
        CHECK(s.controls.dpadLeft <= 3u);
        CHECK(s.controls.dpadRight <= 3u);
        CHECK(s.controls.rewindButton < main::kRewindButtonCount);
        CHECK(s.controls.dpadUp < main::kUpCount);
        CHECK(s.controls.dpadDown < main::kDownCount);
        CHECK(s.controls.allowCodeMenu <= 1u);
        CHECK(s.controls.menuStyle < main::kMenuStyleCount);
        CHECK(s.controls.skipReadyGo <= 1u);
        CHECK(s.controls.replayTakeover <= 1u);
        CHECK(s.controls.drillSuccessSound < game::kDrillSfxSuccessCount);
        CHECK(s.controls.drillMissSound < game::kDrillSfxMissCount);
        CHECK(!main::frameAdvRewindConflict(s.controls.advanceButton, s.controls.rewindButton));

        // Area 3: Display
        CHECK(s.display.hitboxes <= 3u);
        CHECK(s.display.hitboxColorMode < main::kHitboxColorModeCount);
        CHECK(s.display.envCollision <= 1u);
        CHECK(s.display.stageModel <= 1u);
        CHECK(s.display.effects <= 1u);
        CHECK(s.display.hud < main::kMatchHudModeCount);
        CHECK(s.display.models <= 3u);
        CHECK(s.display.debugOverlay <= 1u);
        CHECK(s.display.heatmap <= 3u);
        CHECK(s.display.heatmapColorFrames >= 1u && s.display.heatmapColorFrames <= 30u);
        CHECK(s.display.heatmapOpacity >= 20u && s.display.heatmapOpacity <= 100u);
        CHECK(s.display.heatmapBounds <= 1u);
        CHECK(s.display.grabVisualizer <= 3u);
        CHECK(s.display.psaInspector < main::kPsaTargetCount);
        CHECK(s.display.inputViewer <= 3u);
        CHECK(s.display.diVectorMode < main::kDiGuideModeCount);

        // Area 4 & 5: Info
        for (int side = 0; side < 2; side++)
        {
            CHECK(s.info[side].size < main::kInfoSizeCount);
            for (int r = 0; r < main::kInfoRows; r++)
            {
                CHECK(s.info[side].rows[r] < ui::kInfoValueCount);
            }
        }

        // Area 6: OSD
        CHECK(s.osd.position < osd::kPositionCount);
        CHECK(s.osd.frameAdvantage <= 1u);
        CHECK(s.osd.frameAdvantageOnHit <= 1u);
        CHECK(s.osd.advantageTolerance <= 5u);
        CHECK(s.osd.wavedash <= 1u);
        CHECK(s.osd.lCancel <= 1u);
        CHECK(s.osd.actOos <= 1u);
        CHECK(s.osd.actOoLag <= 1u);
        CHECK(s.osd.jumpCancel <= 1u);
        CHECK(s.osd.fastfall <= 1u);
        CHECK(s.osd.comboCounter <= 1u);
        CHECK(s.osd.sdi <= 1u);
        CHECK(s.osd.ledgedashInfo <= 1u);
        CHECK(s.osd.actOoHitstun <= 1u);
        CHECK(s.osd.actOoAirborne <= 1u);
        CHECK(s.osd.dashback <= 1u);
        CHECK(s.osd.powershield <= 1u);
        CHECK(s.osd.lockoutTimers <= 1u);
        CHECK(s.osd.boostGrab <= 1u);
        CHECK(s.osd.grabBreakout <= 1u);
        CHECK(s.osd.itemThrow <= 1u);
        CHECK(s.osd.maxMessages >= 1u && s.osd.maxMessages <= 6u);
        CHECK(s.osd.bgColor < main::kOsdBgColorCount);
        CHECK(s.osd.bgAlpha <= main::kOsdAlphaMax);
        CHECK(s.osd.menuAccent < main::kMenuAccentCount);
        CHECK(s.osd.infoBgColor < main::kInfoBgColorCount);
        CHECK(s.osd.infoBgAlpha < main::kInfoAlphaCount);
        CHECK(s.osd.timingBar < main::kTimingBarCount);
        CHECK(s.osd.preset < main::kOsdPresetCount);
        CHECK(s.osd.movementFx < main::kMovementFxCount);
        CHECK(s.osd.colorblindMode < main::kColorblindCount);
        CHECK(s.osd.suggestedOsds <= 1u);

        // Area 7 & 12: CPU & CpuTables
        CHECK(s.cpu.percent <= 999u);
        CHECK(s.cpu.lockPercent <= 1u);
        CHECK(s.cpu.options.control <= 1u);
        CHECK(s.cpu.options.behavior <= cpu::kBehaviorPerfectShield);
        CHECK(s.cpu.options.tdi < cpu::kTdiCount);
        CHECK(s.cpu.options.sdiAmount <= 7u);
        CHECK(s.cpu.options.sdiDir <= cpu::kSdiDown);
        CHECK(s.cpu.options.infiniteShields <= 2u);
        CHECK(s.cpu.options.shieldHealth <= 60u);
        CHECK(s.cpu.options.intangible <= cpu::kIntangiblePassThrough);
        CHECK(s.cpu.options.tech < cpu::kTechCount);
        CHECK(s.cpu.options.getup < cpu::kGetupCount);
        CHECK(s.cpu.options.asdi <= cpu::kAsdiDown);
        CHECK(s.cpu.options.shieldAngle <= cpu::kAngleAway);
        CHECK(s.cpu.options.grabEscape <= cpu::kMashPerfect);
        CHECK(s.cpu.options.grabRelease <= cpu::kReleaseAirborne);
        CHECK(s.cpu.options.controlledBy <= 4u);
        CHECK(s.cpu.options.techSound <= 1u);
        CHECK(s.cpu.options.techTrap <= cpu::kTrapLatest);
        CHECK(s.cpu.options.techLockout <= cpu::kLockoutLatest);
        CHECK(s.cpu.options.missTechWait <= 100u);
        CHECK(s.cpu.options.recovery < cpu::kRecoveryCount);
        CHECK(s.cpu.options.ledgeOption < cpu::kLedgeOptionCount);
        CHECK(s.cpu.options.clatterEscape <= 3u);
        CHECK(s.cpu.options.adaptiveMode < cpu::kAdaptiveModeCount);
        CHECK(s.cpu.options.dualStickSdi <= 1u);
        CHECK(s.cpu.options.autoLCancel <= 1u);
        CHECK(s.cpu.options.shfflTiming < cpu::kShfflTimingCount);
        CHECK(s.cpu.options.multiReversal <= 1u);
        for (int t = 0; t < cpu::kRevTriggerCount; t++)
        {
            CHECK(s.cpu.options.revSlot2Delay[t] <= 30u);
            CHECK(s.cpu.options.revSlot2Weight[t] <= 100u);
        }
        CHECK(s.cpu.options.techTrackerOsd <= 1u);
        CHECK(s.cpu.options.shieldTiming < cpu::kShieldTimingCount);
        CHECK(s.cpuTables.ready <= 1u);
        for (int h = 0; h < cpu::kAdvancedHits; h++)
        {
            CHECK(s.cpuTables.hits[h].logic <= cpu::kLogicCustom);
            for (int k = 0; k < 3; k++)
            {
                CHECK(s.cpuTables.hits[h].delay[k] <= 99u);
            }
        }

        // Area 8: Recording
        CHECK(s.recording.randomPercent[0] <= savestate::kMaxRandomPercent);
        CHECK(s.recording.randomPercent[1] <= savestate::kMaxRandomPercent);
        CHECK(s.recording.hmnMode <= 3u);
        CHECK(s.recording.hmnSlot <= 12u);
        CHECK(s.recording.cpuMode <= 4u);
        CHECK(s.recording.cpuSlot <= 12u);
        CHECK(s.recording.mirrored <= 2u);
        CHECK(s.recording.cpuCounter <= 4u);
        CHECK(s.recording.loop <= 1u);
        CHECK(s.recording.autoRestore <= 2u);
        CHECK(s.recording.startPaused <= 1u);
        CHECK(s.recording.takeover <= 2u);
        CHECK(s.recording.manageSide <= 1u);
        CHECK(s.recording.manageSlot <= 11u);
        CHECK(s.recording.manageCopyTo <= 11u);
        CHECK(s.recording.startOnFirstInput <= 1u);
        for (int i = 0; i < 6; i++)
        {
            CHECK(s.recording.hmnChance[i] <= 100u);
            CHECK(s.recording.cpuChance[i] <= 100u);
            CHECK(s.recording.hmnChanceExt[i] <= 100u);
            CHECK(s.recording.cpuChanceExt[i] <= 100u);
        }

        // Area 10 & 11: Tech Invisibility & Character RNG
        CHECK(s.techInvis.mode < main::kTechInvisCount);
        CHECK(s.techInvis.delay <= 15u);
        CHECK(s.techInvis.preTechDrift < main::kPreTechDriftCount);
        CHECK(s.characterRng.peachTurnip < main::kPeachTurnipCount);
        CHECK(s.characterRng.peachSmash < main::kPeachSmashCount);
        CHECK(s.characterRng.gnwHammer < main::kGnwHammerCount);
        CHECK(s.characterRng.luigiMisfire < main::kLuigiMisfireCount);

        // Area 14: Stage Options
        CHECK(s.stageOptions.hazards < main::kStageHazardCount);
        CHECK(s.stageOptions.platformMode < main::kStagePlatMaxChoices);
        CHECK(s.stageOptions.fodLeft < main::kFodHeightCount);
        CHECK(s.stageOptions.fodRight < main::kFodHeightCount);
        CHECK(s.stageOptions.wolfFlashGuide < main::kWolfFlashCount);
        CHECK(s.stageOptions.ledgeGrabBox <= 3u);

        // Area 15: Combo Trainer
        CHECK(s.comboTrainer.enabled <= 1u);
        CHECK(s.comboTrainer.resetTarget < main::kComboResetTargetCount);
        CHECK(s.comboTrainer.fixPosition <= 1u);
        CHECK(s.comboTrainer.randomizePosition <= 1u);
        CHECK(s.comboTrainer.randOnGround <= 1u);
        CHECK(s.comboTrainer.randomizeDamage <= 1u);
        CHECK(s.comboTrainer.recoveryTrainer <= 1u);
        CHECK(s.comboTrainer.comboTimerAdjustment >= -60 && s.comboTrainer.comboTimerAdjustment <= 60);
        CHECK(s.comboTrainer.fixedDamage <= 999u);
        CHECK(s.comboTrainer.fixedDamageMode < main::kComboDmgModeCount);
        CHECK(s.comboTrainer.resetDelay < main::kComboDelayCount);
        CHECK(s.comboTrainer.postHitstunEscape < main::kComboEscapeCount);
        CHECK(s.comboTrainer.recoveryMixup < main::kRecMixupCount);
        CHECK(s.comboTrainer.meterNumbers < main::kStudyModeCount);

        // Area 16: Fighter Mechanics (including Olimar bitpacks)
        CHECK(s.fighterMechanics.olimarPikmin < main::kOlimarPikminCount);
        CHECK(s.fighterMechanics.olimarMaturity < main::kOlimarGlobalMaturityCount);
        CHECK_EQ(0u, static_cast<unsigned>(s.fighterMechanics.reservedNanaThrow));

        // Area 17 & 18: OSD Presets & Drill OSDs
        CHECK(s.osdPresets.movementFxStyle < main::kMovementFxStyleCount);
        CHECK(s.osdPresets.rarOsd <= 1u);
        CHECK(s.osdPresets.bReverseOsd <= 1u);
        CHECK((s.osdPresets.flags & ~main::kOsdFlagsAll) == 0u);
        CHECK((s.comboTrainer.enabledMeters & ~main::kMeterAll) == 0u);
        for (int i = 0; i < main::kDrillOsdSlotCount; i++)
        {
            CHECK((s.drillOsds.slots[i].addedMask & ~0x3FFFFFu) == 0u);
            CHECK((s.drillOsds.slots[i].mutedMask & ~0x3FFFFFu) == 0u);
            CHECK((s.drillOsds.slots[i].addedMask & s.drillOsds.slots[i].mutedMask) == 0u);
        }

        // Area 19: Input Viewer Options
        CHECK(s.inputViewerOpts.mode < main::kViewerModeCount);
        CHECK(s.inputViewerOpts.labels <= 1u);
        CHECK(s.inputViewerOpts.moveFrameData < main::kStudyModeCount);
        CHECK(s.inputViewerOpts.hitboxArrows < main::kStudyModeCount);
    }
    main::resetSettings();
}

// Inactive seam: MenuScope-aware Y: Reset Page preserves hidden mode-managed rows.
TEST(seams, menu_scope_aware_reset_page_skips_hidden_rows)
{
    u8* block = host::fakes::block();
    main::loadSettings(block);
    main::resetSettings();
    Settings& s = main::settings();

    // Mutate both a visible row (playerPercent, cameraMode) and two rows we will hide (gameSpeed, moveStaling).
    s.general.playerPercent = 123;
    s.general.cameraMode = 2;
    s.general.gameSpeed = 3;
    s.general.moveStaling = 0;

    ui::MenuScope scope;
    memset(&scope, 0, sizeof(scope));
    scope.hideOption = hideGameSpeedAndStaling;
    ui::setMenuScope(&scope);

    CHECK(ui::applyMenuDefaultPage(ui::pages::P_GENERAL));
    // Visible rows reset cleanly to defaults:
    CHECK_EQ(0u, s.general.playerPercent);
    CHECK_EQ(0u, s.general.cameraMode);
    // Hidden mode-managed rows remain untouched:
    CHECK_EQ(3u, s.general.gameSpeed);
    CHECK_EQ(0u, s.general.moveStaling);

    // Clear scope (default pass-through): Reset Page resets every row on P_GENERAL.
    ui::setMenuScope(NULL);
    CHECK(ui::applyMenuDefaultPage(ui::pages::P_GENERAL));
    CHECK_EQ(0u, s.general.gameSpeed);
    CHECK_EQ(1u, s.general.moveStaling);
}

// Inactive seam: fighterSwap cast-restriction predicate helper.
TEST(seams, fighter_swap_cast_filter_predicate_and_roster_stepping)
{
    // NULL filter = 100% pass-through.
    CHECK(extra::fighterSwapTargetAllowed(NULL, 0, 0x00));
    CHECK(extra::fighterSwapTargetAllowed(NULL, 1, 0x2D));
    CHECK_EQ(1, extra::fighterSwapStepAllowedRosterIndex(NULL, 0, 0, +1));
    CHECK_EQ(extra::kFighterSwapCount - 1, extra::fighterSwapStepAllowedRosterIndex(NULL, 0, 0, -1));

    // Hover/DJC 6-fighter filter: stepping visits ONLY the 6 allowed kinds.
    const extra::FighterSwapEntry* roster = extra::fighterSwapRoster();
    int idx = extra::fighterSwapStepAllowedRosterIndex(allowOnlyHoverSix, 0, 0, +1);
    int seen = 0;
    int first = idx;
    do
    {
        CHECK(allowOnlyHoverSix(0, roster[idx].gmKind));
        idx = extra::fighterSwapStepAllowedRosterIndex(allowOnlyHoverSix, 0, idx, +1);
        seen++;
        CHECK(seen <= extra::kFighterSwapCount);
    } while (idx != first);
    CHECK_EQ(6, seen);

    // Snake-only P1 lock (slot 0 locked to Snake 0x2A, slot 1 unrestricted).
    int snakeIdx = extra::fighterSwapStepAllowedRosterIndex(allowOnlySnakeP1, 0, 0, +1);
    CHECK_EQ(0x2Au, roster[snakeIdx].gmKind);
    CHECK_EQ(snakeIdx, extra::fighterSwapStepAllowedRosterIndex(allowOnlySnakeP1, 0, snakeIdx, +1));
    CHECK(extra::fighterSwapTargetAllowed(allowOnlySnakeP1, 1, 0x00));

    // Reject-all predicate fails safe by returning startIdx unchanged.
    CHECK_EQ(7, extra::fighterSwapStepAllowedRosterIndex(allowNobody, 0, 7, +1));
    CHECK_EQ(7, extra::fighterSwapStepAllowedRosterIndex(allowNobody, 0, 7, -1));
}

// Adversarial fuzzing #1: High-latency slow-SDHC (setDelay 10..60) + card lock/detach stress.
TEST(fuzz, slow_sdhc_high_latency_lock_and_detach_stress)
{
    static const int kDelays[] = {10, 25, 45, 60};
    for (u32 di = 0; di < sizeof(kDelays) / sizeof(kDelays[0]); di++)
    {
        host::card::reset();
        host::card::setDelay(kDelays[di]);
        u8* block = host::fakes::block();
        memset(block, 0, block::kSize);
        main::loadSettings(block);
        main::resetSettings();

        storage::settingsAttach(block);
        u8 v1 = static_cast<u8>(32 + di * 2);
        u8 v2 = static_cast<u8>(40 + di * 2);
        main::settings().general.ledgeMaxFrames = v1;
        storage::settingsMenuClosed();
        // Poll partway through a slow SDHC write, then change settings again (queues s_again).
        for (int p = 0; p < kDelays[di] / 2; p++)
        {
            storage::settingsUpdate();
        }
        main::settings().general.ledgeMaxFrames = v2;
        storage::settingsMenuClosed();
        // Detach while async write + queued second save are both pending.
        storage::settingsDetach();

        // Reload as a fresh boot and confirm the final persisted value survived.
        memset(block, 0, block::kSize);
        main::loadSettings(block);
        storage::settingsAttach(block);
        CHECK_EQ(v2, main::settings().general.ledgeMaxFrames);

        // Mid-session card lock under high latency must not corrupt existing save on card.
        host::card::setLocked(true);
        main::settings().general.ledgeMaxFrames = 64;
        storage::settingsMenuClosed();
        for (int p = 0; p < kDelays[di] + 5; p++)
        {
            storage::settingsUpdate();
        }
        storage::settingsDetach();
        host::card::setLocked(false);

        memset(block, 0, block::kSize);
        main::loadSettings(block);
        storage::settingsAttach(block);
        CHECK_EQ(v2, main::settings().general.ledgeMaxFrames);
        storage::settingsDetach();
    }
    host::card::reset();
}

// Adversarial fuzzing #2: Binary parsers (BRRES/TEX0/PLT0, ARC/LZ77, storage areas, Huff+LZSS).
TEST(fuzz, adversarial_binary_parsers_never_crash_or_read_oob)
{
    u32 rng = 0xC0FFEE11u;
    u8 buf[512];
    u8 ring[4096];
    u8 texOut[8192];
    char textOut[256];

    for (int iter = 0; iter < 160; iter++)
    {
        u32 len = 1u + (xorshift32(rng) % sizeof(buf));
        for (u32 j = 0; j < len; j++)
        {
            buf[j] = static_cast<u8>(xorshift32(rng) & 0xFFu);
        }
        // Occasionally stamp real magic headers to reach deeper parser branches.
        if ((iter & 3) == 0 && len >= 16)
        {
            memcpy(buf, "bres", 4);
        }
        else if ((iter & 3) == 1 && len >= 64)
        {
            buf[0] = 0x55;
            buf[1] = 0xAA;
            buf[2] = 0x38;
            buf[3] = 0x2D; // U8 ARC magic
        }
        else if ((iter & 3) == 2 && len >= 32)
        {
            buf[0] = 0x10; // LZ77 magic
        }

        // 1. BRRES dictLookup & CI asset parser.
        (void)brres::dictLookup(buf, len, xorshift32(rng) % (len + 8), "InfFace00", 512, (iter & 1) != 0);
        extra::BrresView view;
        if (extra::brresOpen(buf, len, view))
        {
            extra::CiAsset asset;
            memset(&asset, 0, sizeof(asset));
            (void)extra::brresFindCiAsset(view, "InfFace00", asset);
        }

        // 2. BTT ARC entry + LZ77 stream feeder.
        u32 sOff = 0, sComp = 0;
        (void)extra::bttParseOuterArcEntry1(buf, len, sOff, sComp);
        extra::BttTexStream st;
        extra::bttTexStreamInit(st, ring, texOut);
        extra::bttTexStreamFeed(st, buf, len);
        CHECK(st.outPos <= 8192u);

        // 3. Storage area table validation & reader.
        u32 tbl = xorshift32(rng) % (len + 4);
        u16 cnt = static_cast<u16>(xorshift32(rng) % 40);
        bool valid = storage::validAreas(buf, len, tbl, cnt);
        if (valid)
        {
            Settings dummy;
            memset(&dummy, 0, sizeof(dummy));
            storage::AreaStats stats;
            (void)storage::readAreas(buf, len, tbl, cnt, reinterpret_cast<u8*>(&dummy), storage::kAllAreas, stats);
        }

        // 4. Huff+LZSS bounded header safety (only pass >= 128 B buffers with valid zeroed tail).
        if (len >= 128 && (iter % 8) == 0)
        {
            u8 huff[256];
            memset(huff, 0, sizeof(huff));
            memcpy(huff, buf, 95);
            // Force a small valid symbol table (code lengths 0..4) + random bitstream.
            for (int k = 0; k < 95; k++)
            {
                huff[k] = static_cast<u8>(huff[k] & 0x33u);
            }
            u32 tail = len - 95u;
            if (tail > static_cast<u32>(sizeof(huff)) - 95u)
            {
                tail = static_cast<u32>(sizeof(huff)) - 95u;
            }
            memcpy(huff + 95, buf + 95, tail);
            (void)extra::decompressHuffLzss(huff, textOut, 32);
        }
    }
}

// Adversarial fuzzing #3: CuratedIsolation randomized state-transition invariance.
TEST(fuzz, curated_isolation_randomized_state_transitions_preserve_home_lab)
{
    u32 rng = 0x51A7E202u;
    Settings home;
    memset(&home, 0, sizeof(home));
    home.magic = main::kSettingsMagic;
    home.version = main::kSettingsVersion;
    home.size = sizeof(Settings);
    home.general.playerPercent = 42;
    home.general.lockPlayerPercent = 1;
    home.general.gameSpeed = 2;
    home.display.hitboxes = 3;
    home.display.inputViewer = 3;
    home.cpu.percent = 77;
    home.osd.menuAccent = 2;
    home.osd.colorblindMode = 1;
    home.controls.menuStyle = 1;
    home.general.offlineVersus = 0;

    Settings live = home;
    extra::CuratedIsolationState iso;
    extra::curatedIsolationReset(iso);

    u8 expectedAccent = home.osd.menuAccent;
    u8 expectedCb = home.osd.colorblindMode;
    u8 expectedStyle = home.controls.menuStyle;
    u8 expectedVs = home.general.offlineVersus;
    u8 expectedViewerP1 = static_cast<u8>(home.display.inputViewer & 1u);

    for (int step = 0; step < 200; step++)
    {
        u32 op = xorshift32(rng) % 6u;
        if (op == 0)
        {
            u32 allow = xorshift32(rng) & 0x7Fu;
            extra::curatedIsolationEnter(iso, live, allow);
            CHECK_EQ(1u, iso.active);
            CHECK_EQ(0u, live.general.playerPercent);
        }
        else if (op == 1 && iso.active)
        {
            extra::curatedIsolationUpdateAllow(iso, live, xorshift32(rng) & 0x7Fu);
        }
        else if (op == 2 && iso.active)
        {
            // Mutate mode-local Layer-2/3 settings aggressively (must never leak to Home Lab or SD!).
            // Input Viewer bit 0 is Layer-1 P1 personal setup; CPU bit 1 must never be clobbered.
            live.general.playerPercent = static_cast<u16>(xorshift32(rng) % 999u);
            live.display.hitboxes = static_cast<u8>(xorshift32(rng) % 4u);
            live.display.inputViewer = static_cast<u8>(xorshift32(rng) % 4u);
            expectedViewerP1 = static_cast<u8>(live.display.inputViewer & 1u);
            live.cpu.percent = static_cast<u16>(xorshift32(rng) % 999u);
        }
        else if (op == 3 && iso.active)
        {
            // Mutate Layer-1 Global Prefs (MUST propagate to savedView AND survive exit!).
            expectedAccent = static_cast<u8>(xorshift32(rng) % 5u);
            expectedCb = static_cast<u8>(xorshift32(rng) % 4u);
            expectedStyle = static_cast<u8>(xorshift32(rng) % 2u);
            expectedVs = static_cast<u8>(xorshift32(rng) % 2u);
            live.osd.menuAccent = expectedAccent;
            live.osd.colorblindMode = expectedCb;
            live.controls.menuStyle = expectedStyle;
            live.general.offlineVersus = expectedVs;
        }
        else if (op == 4 && iso.active)
        {
            Settings saved = live;
            extra::curatedIsolationProjectSavedView(iso, saved);
            CHECK_EQ(42u, saved.general.playerPercent);
            CHECK_EQ(3u, saved.display.hitboxes);
            CHECK_EQ(static_cast<u8>(2u | expectedViewerP1), saved.display.inputViewer);
            CHECK_EQ(77u, saved.cpu.percent);
            CHECK_EQ(expectedAccent, saved.osd.menuAccent);
            CHECK_EQ(expectedCb, saved.osd.colorblindMode);
            CHECK_EQ(expectedStyle, saved.controls.menuStyle);
            CHECK_EQ(expectedVs, saved.general.offlineVersus);
        }
        else if (op == 5 && iso.active)
        {
            extra::curatedIsolationExit(iso, live);
            CHECK_EQ(0u, iso.active);
            CHECK_EQ(42u, live.general.playerPercent);
            CHECK_EQ(1u, live.general.lockPlayerPercent);
            CHECK_EQ(2u, live.general.gameSpeed);
            CHECK_EQ(3u, live.display.hitboxes);
            CHECK_EQ(static_cast<u8>(2u | expectedViewerP1), live.display.inputViewer);
            CHECK_EQ(77u, live.cpu.percent);
            CHECK_EQ(expectedAccent, live.osd.menuAccent);
            CHECK_EQ(expectedCb, live.osd.colorblindMode);
            CHECK_EQ(expectedStyle, live.controls.menuStyle);
            CHECK_EQ(expectedVs, live.general.offlineVersus);
        }
    }
    if (iso.active)
    {
        extra::curatedIsolationExit(iso, live);
    }
    CHECK_EQ(42u, live.general.playerPercent);
    CHECK_EQ(expectedAccent, live.osd.menuAccent);
}

// Adversarial fuzzing #4: 4-controller arbitrary chord invariants.
TEST(fuzz, four_controller_arbitrary_chord_invariants)
{
    static const u32 kTypes[] = {gfPadType::GCC, gfPadType::WII_CLASSIC, gfPadType::WIIMOTE, gfPadType::NUNCHUK};
    u32 rng = 0x4C04D555u;
    const u32 kDpadBits = game::kPadDUp | game::kPadDDown | game::kPadDLeft;
    for (int i = 0; i < 400; i++)
    {
        u32 ct = kTypes[i & 3];
        u32 held = xorshift32(rng) & 0xFFFFu;
        bool allowMinus = ((i >> 2) & 1) != 0;

        bool ready = game::dpadModifierReady(ct, held, allowMinus);
        bool blocked = game::bareDpadBlockedByModifier(ct, held);
        u32 modBit = game::hotkeyModifierBit(ct);
        u32 hide = game::dpadHideMask(ct, held, kDpadBits, allowMinus, true);

        if (ct == gfPadType::WIIMOTE)
        {
            CHECK_EQ(game::kPadWiiMinus, modBit);
            CHECK_EQ(allowMinus && (held & game::kPadWiiMinus) != 0u, ready);
            CHECK_EQ((held & (game::kPadL | game::kPadR)) != 0u, blocked);
            if (ready)
            {
                u32 want = kDpadBits | ((held & kDpadBits) != 0u ? game::kPadWiiMinus : 0u);
                CHECK_EQ(want, hide);
            }
            else
            {
                CHECK_EQ(0u, hide);
            }
        }
        else
        {
            CHECK(ready);
            CHECK(modBit != 0u);
            if (ct == gfPadType::NUNCHUK)
            {
                CHECK_EQ((held & (game::kPadNunchukC | game::kPadZ)) != 0u, blocked);
            }
            else
            {
                CHECK_EQ((held & (game::kPadL | game::kPadR)) != 0u, blocked);
            }
            CHECK_EQ(kDpadBits, hide);
        }
    }
}

// Adversarial fuzzing #5: NaN / Inf / extreme coordinates in math & HUD core helpers.
TEST(fuzz, nan_inf_and_extreme_coords_in_geom_di_and_heatmap)
{
    const float kNan = makeBitsFloat(0x7FC00000u);
    const float kPosInf = makeBitsFloat(0x7F800000u);
    const float kNegInf = makeBitsFloat(0xFF800000u);
    const float kHuge = 1e30f;
    const float kWeird[] = {kNan, kPosInf, kNegInf, kHuge, -kHuge, 0.0f, -0.0f, 1e-30f};

    // 1. di_picker_core: diPickerSqrt, diNormalizeUnit, resolveSurvivalDi, resolveMaxComboDi, diQuantizeCoord
    for (u32 i = 0; i < sizeof(kWeird) / sizeof(kWeird[0]); i++)
    {
        float sq = extra::diPickerSqrt(kWeird[i]);
        CHECK(math::isFinitef(sq) && sq >= 0.0f);
        float nx = kWeird[i];
        float ny = kWeird[(i + 3) % 8];
        extra::diNormalizeUnit(nx, ny);
        CHECK(math::isFinitef(nx) && math::isFinitef(ny));
        extra::DiVectorResult rs = extra::resolveSurvivalDi(kWeird[i], ny, 0.0f, 0.0f, 1.0f);
        extra::DiVectorResult rc = extra::resolveMaxComboDi(kWeird[i], ny, 0.0f, 0.0f, 1.0f);
        CHECK(math::isFinitef(rs.dx) && math::isFinitef(rs.dy));
        CHECK(math::isFinitef(rc.dx) && math::isFinitef(rc.dy));
        s16 q = extra::diQuantizeCoord(kWeird[i]);
        CHECK(q >= -32760 && q <= 32760);
    }

    // 2. hitbox_heatmap_core: NaN/Inf capsules and bounds clamping must NEVER poison HitboxBounds
    extra::HitboxBounds b;
    extra::boundsReset(b);
    for (u32 i = 0; i < sizeof(kWeird) / sizeof(kWeird[0]); i++)
    {
        float p1[3] = {kWeird[i], kWeird[(i + 1) % 8], 0.0f};
        float p2[3] = {kWeird[(i + 2) % 8], kWeird[(i + 3) % 8], 0.0f};
        bool hit = extra::boundsAccumulateCapsule(b, 0.0f, 0.0f, p1, p2, kWeird[(i + 4) % 8]);
        if (hit)
        {
            CHECK(math::isFinitef(b.worldXMin) && math::isFinitef(b.worldXMax));
            CHECK(math::isFinitef(b.worldYMin) && math::isFinitef(b.worldYMax));
            CHECK(math::isFinitef(b.width) && math::isFinitef(b.height));
        }
        u32 hc = extra::heatmapColor(static_cast<u8>(i * 37), static_cast<u8>(i == 0 ? 0 : i),
                                     extra::opacityPercentToAlpha(static_cast<u8>(i * 40)));
        CHECK(hc != 0u || extra::opacityPercentToAlpha(static_cast<u8>(i * 40)) == 0u);
    }
    // Valid finite capsule still succeeds cleanly.
    extra::boundsReset(b);
    float ok1[3] = {10.0f, 5.0f, 0.0f};
    float ok2[3] = {15.0f, 8.0f, 0.0f};
    CHECK(extra::boundsAccumulateCapsule(b, 0.0f, 0.0f, ok1, ok2, 3.0f));
    CHECK(b.valid);

    // 3. stage_geom_math: offstage/ledge/platform guards on invalid & extreme StageGeometry
    extra::StageGeometry g;
    memset(&g, 0, sizeof(g));
    CHECK(!extra::isOffstageGeom(g, kNan, kPosInf));
    g.floor.valid = true;
    g.floor.leftX = -80.0f;
    g.floor.rightX = 80.0f;
    g.floor.centerY = 0.0f;
    CHECK(extra::isOffstageGeom(g, kHuge, 0.0f));
    CHECK(extra::isOffstageGeom(g, -kHuge, 0.0f));
    CHECK(!extra::isOffstageGeom(g, 0.0f, 10.0f));
}

TEST(guardrails, network_heap_reserve_enforces_costume_floor_and_fails_closed)
{
    // Exact boundary: kCostumeReserve (0x110000) + kPoolBlockHeader (0x20) + 64 bytes.
    const u32 kNeed = 64u;
    const u32 kMinRoom = game::kCostumeReserve + game::kPoolBlockHeader + kNeed;

    // 1 byte short of costume reserve + header + request must fail closed (NULL).
    host::fakes::setHeapRoom(Heaps::Network, kMinRoom - 1u);
    CHECK(game::allocNetworkReserve(kNeed, game::kCostumeReserve, true) == NULL);

    // Exact boundary must succeed and zero the returned payload.
    host::fakes::setHeapRoom(Heaps::Network, kMinRoom);
    u8* p = static_cast<u8*>(game::allocNetworkReserve(kNeed, game::kCostumeReserve, true));
    REQUIRE(p != NULL);
    for (u32 i = 0; i < kNeed; i++)
    {
        CHECK_EQ(0u, static_cast<u32>(p[i]));
    }
    // Second alloc with no remaining headroom above kCostumeReserve must fail closed.
    CHECK(game::allocNetworkReserve(32u, game::kCostumeReserve, true) == NULL);
    free(p);

    // Zero-size and u32-wraparound reserve/size requests always fail closed (NULL).
    CHECK(game::allocNetworkReserve(0u, game::kCostumeReserve, true) == NULL);
    CHECK(game::allocNetworkReserve(64u, 0xFFFFFFFFu, true) == NULL);
    CHECK(game::allocNetworkReserve(64u, 0xFFFFFFFFu - game::kPoolBlockHeader + 1u, true) == NULL);
    CHECK(game::allocNetworkReserve(0xFFFFFFFFu, game::kCostumeReserve, true) == NULL);

    // Custom lower transient reserve (e.g. kMinTransientReserve) cannot dip below kMinTransientReserve.
    host::fakes::setHeapRoom(Heaps::Network, game::kMinTransientReserve + game::kPoolBlockHeader + 31u);
    CHECK(game::allocNetworkReserve(32u, 0u, false) == NULL);
    host::fakes::setHeapRoom(Heaps::Network, game::kMinTransientReserve + game::kPoolBlockHeader + 32u);
    void* t = game::allocNetworkReserve(32u, 0u, false);
    REQUIRE(t != NULL);
    free(t);
}
}
