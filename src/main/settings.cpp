#include "main/settings.h"

#include <string.h>

#include "extra/olimar_pikmin_logic.h"
#include "main/cpu/actions.h"
#include "main/cpu/lab_data.h"
#include "main/game/overlays.h"
#include "main/storage/areas.h"
#include "main/ui/lab_menu.h"
#include "main/ui/osd_place.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/suggested_osds.h"
#include "shared/game/menu_sound.h"

namespace tm {
namespace main {
    static Settings* s_settings = NULL;
#ifndef __MWERKS__
    // Used only if no block was handed over (never expected while attached).
    static Settings s_fallback;
#endif

    static u8 clampU8(u8 v, u8 hi)
    {
        return v > hi ? hi : v;
    }

    void rebalanceWeights(u8* chance, int count, u32 enabled, int keep)
    {
        int active = 0;
        int others = 0;
        bool keepActive = keep >= 0 && keep < count && (enabled & (1u << keep)) != 0;
        for (int i = 0; i < count; i++)
        {
            if (!(enabled & (1u << i)))
            {
                chance[i] = 0;
            }
            else
            {
                active++;
                if (i == keep)
                {
                    if (chance[i] > 100)
                    {
                        chance[i] = 100;
                    }
                }
                else
                {
                    others += chance[i];
                }
            }
        }
        if (active == 0)
        {
            return;
        }
        int left = 100 - (keepActive ? chance[keep] : 0);
        int given = 0;
        int last = -1;
        for (int i = 0; i < count; i++)
        {
            if (!(enabled & (1u << i)) || (keepActive && i == keep))
            {
                continue;
            }
            int n = keepActive ? active - 1 : active;
            chance[i] = static_cast<u8>(others > 0 ? chance[i] * left / others : left / n);
            given += chance[i];
            last = i;
        }
        if (last >= 0)
        {
            chance[last] = static_cast<u8>(chance[last] + left - given);
        }
        else if (keepActive)
        {
            chance[keep] = 100;
        }
    }

    void sanitizeSettings(Settings& s)
    {
        cpu::CpuTables& t = s.cpuTables;
        t.ready = t.ready != 0 ? 1 : 0;
        static const u8 kActionMax[3] = {ui::pages::kCounterGroundSize - 1, ui::pages::kCounterAirSize - 1,
                                         ui::pages::kCounterShieldSize - 1};
        for (int i = 0; i < cpu::kAdvancedHits; i++)
        {
            cpu::AdvancedHit& h = t.hits[i];
            h.logic = clampU8(h.logic, cpu::kLogicCustom);
            for (int k = 0; k < 3; k++)
            {
                h.action[k] = clampU8(h.action[k], kActionMax[k]);
                h.delay[k] = clampU8(h.delay[k], 99);
            }
        }
        if (t.poolReady == 0)
        {
            cpu::poolTablesDefaults(t);
        }
        else
        {
            t.poolReady = 1;
            for (int k = 0; k < cpu::kListCount; k++)
            {
                cpu::poolSanitize(k, t.poolBits[k]);
            }
            if (t.customDiX < -100) t.customDiX = -100;
            else if (t.customDiX > 100) t.customDiX = 100;
            if (t.customDiY < -100) t.customDiY = -100;
            else if (t.customDiY > 100) t.customDiY = 100;
        }

        // Group kGroupJumps is marked unavailable in the menu, so clampAll skips it.
        for (int side = 0; side < kSideCount; side++)
        {
            for (int g = 0; g < kOverlayGroups; g++)
            {
                s.overlay[side].groups[g] = clampU8(s.overlay[side].groups[g], game::kOverlayChoiceCount - 1);
            }
        }
        // Upgrade legacy timingBar >= kTimingBarCount (retired ActOut/Both) -> Off,
        // legacy 0..10 OSD opacity -> 3-choice OSD Style, and deprecated TechInvis All -> Hide CPU.
        if (s.osd.timingBar >= kTimingBarCount)
        {
            s.osd.timingBar = kTimingBarOff;
        }
        if (s.osd.bgAlpha > kOsdStyleSolid)
        {
            s.osd.bgAlpha = kOsdStyleSmoked;
        }
        for (int i = 0; i < kOsdCustomSlotCount; i++)
        {
            s.osdPresets.customMask[i] &= (kOsdCustomSavedBit | 0x3FFFFFu);
        }
        if (s.osd.preset >= kOsdPresetCustom1)
        {
            bool validSlot = false;
            u32 slotMask = ui::osdPresetMask(s.osd.preset, s.osdPresets, &validSlot);
            u32 curMask = ui::homeLabOsdMask(s);
            if (!validSlot || slotMask != curMask)
            {
                s.osd.preset = ui::matchOsdPresetForMask(curMask, s.osdPresets);
            }
        }
        if (s.techInvis.mode == kTechInvisAll)
        {
            s.techInvis.mode = kTechInvisCpu;
        }
        if (s.comboTrainer.comboTimerAdjustment < -60)
        {
            s.comboTrainer.comboTimerAdjustment = -60;
        }
        else if (s.comboTrainer.comboTimerAdjustment > 60)
        {
            s.comboTrainer.comboTimerAdjustment = 60;
        }
        if (s.comboTrainer.fixedDamage > 999)
        {
            s.comboTrainer.fixedDamage = 999;
        }
        u8* const chanceArrays[4] = {
            s.recording.hmnChance, s.recording.hmnChanceExt, s.recording.cpuChance, s.recording.cpuChanceExt
        };
        for (int a = 0; a < 4; a++)
        {
            for (int i = 0; i < 6; i++)
            {
                chanceArrays[a][i] = clampU8(chanceArrays[a][i], 100);
            }
        }

        for (int i = 0; i < 4; i++)
        {
            s.cpu.options.revSlot2Weight[i] = clampU8(s.cpu.options.revSlot2Weight[i], 100);
        }

        // Packed 16-bit clamps for zero-based u8 fields with hi <= 63:
        // bits 6..15 = offset in Settings (< 1024), bits 0..5 = max value (<= 63).
        TM_STATIC_ASSERT(sizeof(Settings) <= 1024, tm_zero_clamps_offset_fits_10_bits);
#define TM_CL0(f, hi)                                                                                          \
    static_cast<u16>((offsetof(Settings, f) << 6)                                                              \
                     | (static_cast<u32>(hi) + 0u * static_cast<u32>(sizeof(char[(hi) <= 63 ? 1 : -1]))))
        static const u16 kZeroClamps[] = {
            TM_CL0(general.ledgeGalint, 1),
            TM_CL0(general.diDisplay, 1),
            TM_CL0(general.frameMeter, kFrameMeterOn),
            TM_CL0(general.comboCounter, kComboCounterModeCount - 1),
            TM_CL0(controls.dpadUp, kUpCount - 1),
            TM_CL0(controls.dpadDown, kDownCount - 1),
            TM_CL0(controls.menuStyle, kMenuStyleCount - 1),
            TM_CL0(display.hud, kMatchHudModeCount - 1),
            TM_CL0(display.heatmap, 3),
            TM_CL0(display.heatmapBounds, 1),
            TM_CL0(display.grabVisualizer, 3),
            TM_CL0(display.hitboxColorMode, kHitboxColorModeCount - 1),
            TM_CL0(display.diVectorMode, kDiGuideModeCount - 1),
            TM_CL0(controls.advanceButton, kAdvanceButtonCount - 1),
            TM_CL0(controls.rewindButton, kRewindButtonCount - 1),
            TM_CL0(controls.skipReadyGo, 1),
            TM_CL0(controls.replayTakeover, 1),
            TM_CL0(controls.drillSuccessSound, game::kDrillSfxSuccessCount - 1),
            TM_CL0(controls.drillMissSound, game::kDrillSfxMissCount - 1),
            TM_CL0(controls.hideShortReplays, 1),
            TM_CL0(controls.snapbackFilter, 1),
            TM_CL0(recording.takeover, 2),
            TM_CL0(display.psaInspector, kPsaTargetCount - 1),
            TM_CL0(info[0].size, kInfoSizeCount - 1),
            TM_CL0(info[1].size, kInfoSizeCount - 1),
            TM_CL0(recording.hmnSlot, 12),
            TM_CL0(recording.cpuSlot, 12),
            TM_CL0(recording.loop, 1),
            TM_CL0(recording.autoRestore, 2),
            TM_CL0(recording.startOnFirstInput, 1),
            TM_CL0(recording.respawnAutoDrop, 1),
            TM_CL0(recording.savestateRng, kSavestateRngCount - 1),
            TM_CL0(stageOptions.hazards, kStageHazardCount - 1),
            TM_CL0(stageOptions.platformMode, kStagePlatMaxChoices - 1),
            TM_CL0(stageOptions.fodLeft, kFodHeightCount - 1),
            TM_CL0(stageOptions.fodRight, kFodHeightCount - 1),
            TM_CL0(stageOptions.wolfFlashGuide, kWolfFlashCount - 1),
            TM_CL0(stageOptions.ledgeGrabBox, 3),
            TM_CL0(stageOptions.labItemChoice, 8),
            TM_CL0(stageOptions.labItemFuse, 1),
            TM_CL0(stageOptions.kirbyCopyHat, kKirbyCopyCount - 1),
            TM_CL0(osd.position, osd::kPositionCount - 1),
            TM_CL0(osd.comboCounter, 1),
            TM_CL0(osd.advantageTolerance, 5),
            TM_CL0(osd.bgColor, kOsdBgColorCount - 1),
            TM_CL0(osd.infoBgColor, kInfoBgColorCount - 1),
            TM_CL0(osd.infoBgAlpha, kInfoAlphaCount - 1),
            TM_CL0(osd.menuAccent, kMenuAccentCount - 1),
            TM_CL0(osd.timingBar, kTimingBarCount - 1),
            TM_CL0(osd.movementFx, kMovementFxCount - 1),
            TM_CL0(osdPresets.movementFxStyle, kMovementFxStyleCount - 1),
            TM_CL0(osdPresets.rarOsd, 1),
            TM_CL0(osdPresets.bReverseOsd, 1),
            TM_CL0(osd.colorblindMode, kColorblindCount - 1),
            TM_CL0(osd.suggestedOsds, 1),
            TM_CL0(cpu.options.control, 1),
            TM_CL0(cpu.options.recovery, 2),
            TM_CL0(cpu.options.tdi, cpu::kTdiCount - 1),
            TM_CL0(cpu.options.tech, cpu::kTechCount - 1),
            TM_CL0(cpu.options.getup, cpu::kGetupCount - 1),
            TM_CL0(cpu.options.shieldHealth, cpu::kShieldFull),
            TM_CL0(cpu.options.controlledBy, 4),
            TM_CL0(cpu.options.clatterEscape, 3),
            TM_CL0(cpu.options.techLockout, 1),
            TM_CL0(cpu.options.shieldTiming, cpu::kShieldTimingCount - 1),
            TM_CL0(cpu.options.autoLCancel, 1),
            TM_CL0(cpu.options.multiReversal, 1),
            TM_CL0(cpu.options.revSlot2Delay[0], 30),
            TM_CL0(cpu.options.revSlot2Delay[1], 30),
            TM_CL0(cpu.options.revSlot2Delay[2], 30),
            TM_CL0(cpu.options.revSlot2Delay[3], 30),
            TM_CL0(overlay[0].preset, 4),
            TM_CL0(overlay[1].preset, 4),
            TM_CL0(comboTrainer.enabled, 1),
            TM_CL0(comboTrainer.fixPosition, 1),
            TM_CL0(comboTrainer.randOnGround, 1),
            TM_CL0(comboTrainer.resetTarget, kComboResetTargetCount - 1),
            TM_CL0(comboTrainer.fixedDamageMode, kComboDmgModeCount - 1),
            TM_CL0(comboTrainer.resetDelay, kComboDelayCount - 1),
            TM_CL0(comboTrainer.postHitstunEscape, kComboEscapeCount - 1),
            TM_CL0(comboTrainer.recoveryTrainer, 1),
            TM_CL0(comboTrainer.recoveryMixup, kRecMixupCount - 1),
            TM_CL0(comboTrainer.meterNumbers, kStudyModeCount - 1),
            TM_CL0(techInvis.mode, kTechInvisCount - 1),
            TM_CL0(techInvis.preTechDrift, kPreTechDriftCount - 1),
            TM_CL0(inputViewerOpts.mode, kViewerModeCount - 1),
            TM_CL0(inputViewerOpts.labels, 1),
            TM_CL0(inputViewerOpts.moveFrameData, kStudyModeCount - 1),
            TM_CL0(inputViewerOpts.hitboxArrows, kStudyModeCount - 1),
            TM_CL0(inputViewerOpts.fighterTechOverlay, 1),
            TM_CL0(inputViewerOpts.threatRange, 3),
            TM_CL0(inputViewerOpts.autoFade, kAutoFadeCount - 1),
            TM_CL0(inputViewerOpts.threatTrigger, kThreatTrigCount - 1),
            TM_CL0(characterRng.gnwHammer, kGnwHammerCount - 1),
            TM_CL0(characterRng.luigiMisfire, kLuigiMisfireCount - 1),
            TM_CL0(fighterMechanics.snakeCypher, kSnakeCypherCount - 1),
            TM_CL0(fighterMechanics.reservedNanaThrow, 0),
            TM_CL0(fighterKits.bowserFireball, kBowserFireCount - 1),
            TM_CL0(fighterKits.warioManWaft, kWarioManWaftCount - 1),
            TM_CL0(fighterKits.zssFlipJump, kMechToggleCount - 1),
            TM_CL0(fighterKits.ikeQdCharge, kIkeQdCount - 1),
            TM_CL0(fighterKits.knucklesGlide, kMechToggleCount - 1),
            TM_CL0(fighterKits.mkGlide, kMechToggleCount - 1),
            TM_CL0(fighterKits.pitGlide, kMechToggleCount - 1),
            TM_CL0(fighterKits.charizardGlide, kMechToggleCount - 1),
            TM_CL0(fighterKits.olimarShuffleOnReset, 1),
            TM_CL0(fighterKits.icNanaState, kIcNanaStateCount - 1),
            TM_CL0(fighterKits.icNanaOffset, kIcOffsetCount - 1),
            TM_CL0(fighterKits.icNanaAi, kIcAiCount - 1),
            TM_CL0(fighterKits.luigiMisfirePower, kLuigiPowerCount - 1),
            TM_CL0(fighterKits.luigiCyclone, kMechToggleCount - 1),
            TM_CL0(fighterKits.gnwBucketPower, kGnwPowerCount - 1),
            TM_CL0(fighterKits.startHoldingItem, 1),
            TM_CL0(inputHistory.mode, kInputHistCount - 1),
            TM_CL0(inputHistory.bg, 1),
        };
#undef TM_CL0
        u8* raw = reinterpret_cast<u8*>(&s);
        for (u32 i = 0; i < sizeof(kZeroClamps) / sizeof(kZeroClamps[0]); i++)
        {
            u16 e = kZeroClamps[i];
            u8& v = raw[e >> 6];
            u8 hi = static_cast<u8>(e & 0x3Fu);
            if (v > hi)
            {
                v = hi;
            }
        }
        struct U8RangeClamp {
            u16 offset;
            u8 lo;
            u8 hi;
        };
#define TM_CLAMP(f, lo, hi) {offsetof(Settings, f), lo, hi}
        static const U8RangeClamp kRangeClamps[] = {
            TM_CLAMP(general.ledgeMaxFrames, 30, 64),
            TM_CLAMP(controls.advanceDelay, 5, 60),
            TM_CLAMP(display.heatmapOpacity, 20, 100),
            TM_CLAMP(display.heatmapColorFrames, 1, 30),
        };
#undef TM_CLAMP
        for (u32 i = 0; i < sizeof(kRangeClamps) / sizeof(kRangeClamps[0]); i++)
        {
            u8& v = raw[kRangeClamps[i].offset];
            if (v < kRangeClamps[i].lo)
            {
                v = kRangeClamps[i].lo;
            }
            else if (v > kRangeClamps[i].hi)
            {
                v = kRangeClamps[i].hi;
            }
        }

        s.comboTrainer.enabledMeters &= kMeterAll;
        s.osdPresets.flags &= kOsdFlagsAll;
        if (frameAdvRewindConflict(s.controls.advanceButton, s.controls.rewindButton))
        {
            s.controls.rewindButton = kRewindNone;
        }
        for (int i = 0; i < kDrillOsdSlotCount; i++)
        {
            s.drillOsds.slots[i].addedMask &= 0x3FFFFFu;
            s.drillOsds.slots[i].mutedMask &= 0x3FFFFFu;
            s.drillOsds.slots[i].addedMask &= ~s.drillOsds.slots[i].mutedMask;
        }
        s.controls.startOpensMenu = kDefaultStartOpensMenu;
        extra::olimarSanitizeSettings(s.fighterMechanics);
    }

    Settings& settings()
    {
#ifdef __MWERKS__
        return *s_settings;
#else
        return s_settings != NULL ? *s_settings : s_fallback;
#endif
    }

    static void applyNonMenuAreaDefaults(Settings& s, u32 areaMask)
    {
        struct AreaDef {
            u16 offset;
            u8 area;
            u8 val;
        };
#define TM_ADEF(a, f, v) {offsetof(Settings, f), storage::a, static_cast<u8>(v)}
        static const AreaDef kDefs[] = {
            TM_ADEF(kAreaGeneral, general.ledgeMaxFrames, 50),
            TM_ADEF(kAreaGeneral, general.ledgeGalint, 1),
            TM_ADEF(kAreaControls, controls.advanceDelay, 30),
            TM_ADEF(kAreaControls, controls.startOpensMenu, kDefaultStartOpensMenu),
            TM_ADEF(kAreaDisplay, display.heatmapOpacity, 60),
            TM_ADEF(kAreaDisplay, display.heatmapColorFrames, 5),
            TM_ADEF(kAreaInfoHmn, info[kSideHuman].size, kInfoMedium),
            TM_ADEF(kAreaInfoCpu, info[kSideCpu].size, kInfoMedium),
            TM_ADEF(kAreaOsd, osd.position, osd::kPositionSides),
            TM_ADEF(kAreaOsd, osd.advantageTolerance, 1),
            TM_ADEF(kAreaOsd, osd.bgAlpha, kDefaultOsdAlpha),
            TM_ADEF(kAreaOsd, osd.bgColor, kDefaultOsdBgColor),
            TM_ADEF(kAreaOsd, osd.maxMessages, 3),
            TM_ADEF(kAreaCpu, cpu.options.control, cpu::kControlLab),
            TM_ADEF(kAreaCpu, cpu.options.recovery, cpu::kRecoveryPPlusAi),
            TM_ADEF(kAreaCpu, cpu.options.shieldTiming, cpu::kShieldTimingFullMove),
            TM_ADEF(kAreaCpu, cpu.options.shieldHealth, cpu::kShieldFull),
            TM_ADEF(kAreaCpu, cpu.options.autoLCancel, 1),
            TM_ADEF(kAreaRecording, recording.hmnSlot, 1),
            TM_ADEF(kAreaRecording, recording.cpuSlot, 1),
            TM_ADEF(kAreaRecording, recording.cpuCounter, 1),
            TM_ADEF(kAreaRecording, recording.startOnFirstInput, 1),
            TM_ADEF(kAreaComboTrainer, comboTrainer.resetDelay, kComboDelay30),
            TM_ADEF(kAreaFighterMechanics, fighterMechanics.olimarPullAndWhistle, kOlimarPullPoolAll),
        };
#undef TM_ADEF
        u8* raw = reinterpret_cast<u8*>(&s);
        for (u32 i = 0; i < sizeof(kDefs) / sizeof(kDefs[0]); i++)
        {
            if (areaMask & storage::areaBit(kDefs[i].area))
            {
                raw[kDefs[i].offset] = kDefs[i].val;
            }
        }
        if (areaMask & storage::areaBit(storage::kAreaCpuTables))
        {
            cpu::tablesDefaults(s.cpuTables);
        }
    }

    void resetSettings()
    {
        Settings& s = settings();
        memset(&s, 0, sizeof(Settings));
        s.magic = kSettingsMagic;
        s.version = kSettingsVersion;
        s.size = sizeof(Settings);
        // Every value a menu row shows takes that row's default.
        ui::applyMenuDefaults();
        applyNonMenuAreaDefaults(s, storage::kAllAreas);
    }

#pragma dont_inline on
    static bool finishReset(bool ok)
    {
        if (ok)
        {
            ui::clampSettings();
            sanitizeSettings(settings());
        }
        return ok;
    }
#pragma dont_inline reset

    // Exported for callers outside the main module (e.g. extra UI shells).
#pragma force_active on
    u32 resetSettingsAreas(u32 areaMask)
    {
        Settings& s = settings();
        u8* base = reinterpret_cast<u8*>(&s);
        u32 done = 0;
        u32 bit = 2u;
        for (int id = 1; id <= storage::kAreaLast; id++, bit <<= 1)
        {
            u16 off, sz;
            if ((areaMask & bit) == 0 || !storage::areaBounds(id, off, sz))
            {
                continue;
            }
            memset(base + off, 0, sz);
            ui::applyMenuDefaultRange(off, sz);
            done |= bit;
        }
        applyNonMenuAreaDefaults(s, done);
        finishReset(done != 0);
        return done;
    }
#pragma force_active reset

    bool resetSettingsPage(int pageId)
    {
        bool ok = ui::applyMenuDefaultPage(pageId);
        if (ok && pageId == ui::pages::P_HUD_OVERLAYS)
        {
            settings().stageOptions.wolfFlashGuide = kWolfFlashOff;
        }
        return finishReset(ok);
    }

    bool resetSettingsOption(int pageId, int row)
    {
        bool ok = ui::applyMenuDefaultOption(pageId, row);
        if (ok && pageId == ui::pages::P_HUD_OVERLAYS && row == ui::pages::kHudOverlaysFighterTechRow)
        {
            settings().stageOptions.wolfFlashGuide = kWolfFlashOff;
        }
        return finishReset(ok);
    }

    bool resetSettingsArea(int areaId)
    {
        if (static_cast<u32>(areaId - 1) >= static_cast<u32>(storage::kAreaLast))
        {
            return false;
        }
        return resetSettingsAreas(storage::areaBit(areaId)) != 0;
    }

    void bindSettings(u8* block)
    {
        s_settings = reinterpret_cast<Settings*>(block);
    }

    bool loadSettings(u8* block)
    {
        s_settings = reinterpret_cast<Settings*>(block);
        Settings& s = settings();
        bool reset = s.magic != kSettingsMagic || s.version != kSettingsVersion || s.size != sizeof(Settings);
        if (reset)
        {
            resetSettings();
        }
        finishReset(true);
        return reset;
    }

    // Intangibility (NoReaction) holds the CPU at 0%.
    static bool cpuAtZero(const Settings& s)
    {
        return s.cpu.options.intangible == cpu::kIntangibleNoReaction && s.cpu.options.control == cpu::kControlLab;
    }

    u16 percentSetting(int side)
    {
        const Settings& s = settings();
        if (side == kSideCpu)
        {
            return cpuAtZero(s) ? 0 : s.cpu.percent;
        }
        return s.general.playerPercent;
    }

    bool lockSetting(int side)
    {
        const Settings& s = settings();
        return side == kSideCpu ? s.cpu.lockPercent || cpuAtZero(s) : s.general.lockPlayerPercent != 0;
    }
}
}
