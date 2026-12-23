#include "main/storage/settings_file.h"

#include <memory.h>
#include <stddef.h>
#ifdef __MWERKS__
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#endif

#include "main/extra.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/notice.h"
#include "main/ui/lab_menu.h"
#include "main/ui/suggested_osds.h"
#include "shared/log.h"

namespace tm {
namespace storage {
    using main::Settings;

    enum {
        // Worst-case size across all feature areas (checked at build time
        // in areas.cpp against kSettingsFileCap).
        kFileCap = kSettingsFileCap
    };

    // Fields kept for the session only: the card never restores them, so the
    // next boot starts with their vanilla/quiet defaults (zero SD format bump).
    // Personal rig prefs (Controls, OSDs, Input Viewer/Timing Bar, Movement FX,
    // Overlays, DI Display, Frame Meter, Combo Counter, Fighter Tech, Study
    // prefs, Respawn Auto-Drop, Savestate RNG, cpuTables) persist to SD.
    struct Range {
        u16 offset;
        u16 size;
    };
#define TM_SESSION(f) {offsetof(Settings, f), sizeof(((Settings*)0)->f)}
#define TM_SESSION_SPAN(from, endExcl)                                                                      \
    {offsetof(Settings, from), offsetof(Settings, endExcl) - offsetof(Settings, from)}
    static const Range kSessionOnly[] = {
        // general: playerPercent, lockPlayerPercent, frameAdvance, ledgeHud
        TM_SESSION_SPAN(general.playerPercent, general.ledgeMaxFrames),
        // general: cameraMode, gameSpeed, moveStaling
        TM_SESSION_SPAN(general.cameraMode, general.diDisplay),
        TM_SESSION(general.playerInfiniteShields),
        // display: debugOverlay, hud, hitboxes, models, envCollision, stageModel,
        // effects, heatmap, heatmapBounds, heatmapOpacity, heatmapColorFrames, grabVisualizer
        TM_SESSION_SPAN(display.debugOverlay, display.inputViewer),
        TM_SESSION(display.psaInspector),
        TM_SESSION(info),
        // cpu: percent, lockPercent, options.control
        TM_SESSION_SPAN(cpu.percent, cpu.options.behavior),
        TM_SESSION(cpu.options.intangible),
        TM_SESSION(cpu.options.controlledBy),
        TM_SESSION(comboTrainer.enabled),
        TM_SESSION(comboTrainer.recoveryTrainer),
        // Recording: randomPercent[2] and all live modes/slots/chances up to Respawn Auto-Drop
        // (Respawn Auto-Drop and Savestate RNG persist to SD).
        TM_SESSION_SPAN(recording.randomPercent, recording.respawnAutoDrop),
        TM_SESSION(techInvis),
        TM_SESSION(characterRng),
        TM_SESSION(stageOptions),
        TM_SESSION(fighterMechanics),
        TM_SESSION(inputViewerOpts.threatRange),
        TM_SESSION(inputViewerOpts.threatTrigger),
        TM_SESSION(fighterKits),
    };
#undef TM_SESSION_SPAN
#undef TM_SESSION
    enum { kSessionCount = sizeof(kSessionOnly) / sizeof(kSessionOnly[0]) };
    TM_STATIC_ASSERT(kSessionCount == 19, tm_v1_session_count_match);

    // Single 32-byte aligned file buffer used for builds, writes, and holding
    // the newest loaded file, with 256-byte tail for v1 session preservation
    // (allocated in Heaps::Network on console).
    enum { kV1SessionCap = 256 };
    static State* s_state = NULL;
    static DualSlotFile s_driver;
    static u8* s_file = NULL;
#ifndef __MWERKS__
    static u8 s_fileStatic[kFileCap + kV1SessionCap];
#endif

    static bool validateSettings(const u8* buf, u32 size, u16)
    {
        const SettingsHead* head = reinterpret_cast<const SettingsHead*>(buf + sizeof(FileHeader));
        return validAreas(buf, size, sizeof(FileHeader) + sizeof(SettingsHead), head->areaCount);
    }

    static const DualSlotSpec kSpec = {
        {"settings-a.bin", "settings-b.bin"},
        kSettingsMagic,
        kSettingsFormat,
        kSettingsFormat,
        sizeof(FileHeader) + sizeof(SettingsHead),
        kFileCap,
        validateSettings
    };

    static void ensureFileBuf()
    {
        if (s_file != NULL)
        {
            return;
        }
#ifdef __MWERKS__
        // Standalone Heaps::Network block (outside main's s_netSlab) so an
        // async SDIO kBusy timeout at detach can drop s_file without pinning
        // the entire main slab.
        s_file = static_cast<u8*>(
            game::allocNetworkReserve(static_cast<u32>(kFileCap + kV1SessionCap), game::kCostumeReserve, true));
        if (s_file == NULL)
        {
            TM_LOG("storage: settings file buffer alloc failed (%u B in Network)\n",
                   static_cast<unsigned>(kFileCap + kV1SessionCap));
        }
#else
        s_file = s_fileStatic;
#endif
    }
    static bool s_again = false; // closed again while writing
    static u32 s_pendingView = 0;

    // Pending v1 -> v2 upgrade modal state (held in s_file until confirmed).
    static bool s_v1Pending = false;
    static int s_v1Affected = 0;
    static u32 s_v1UnchangedMask = 0;
    static u32 s_v1FileSize = 0;
    enum {
        kV1SessionBytes =
            (offsetof(Settings, general.ledgeMaxFrames) - offsetof(Settings, general.playerPercent))
            + (offsetof(Settings, general.diDisplay) - offsetof(Settings, general.cameraMode))
            + sizeof(((Settings*)0)->general.playerInfiniteShields)
            + (offsetof(Settings, display.inputViewer) - offsetof(Settings, display.debugOverlay))
            + sizeof(((Settings*)0)->display.psaInspector) + sizeof(((Settings*)0)->info)
            + (offsetof(Settings, cpu.options.behavior) - offsetof(Settings, cpu.percent))
            + sizeof(((Settings*)0)->cpu.options.intangible) + sizeof(((Settings*)0)->cpu.options.controlledBy)
            + sizeof(((Settings*)0)->comboTrainer.enabled) + sizeof(((Settings*)0)->comboTrainer.recoveryTrainer)
            + (offsetof(Settings, recording.respawnAutoDrop) - offsetof(Settings, recording.randomPercent))
            + sizeof(((Settings*)0)->techInvis) + sizeof(((Settings*)0)->characterRng)
            + sizeof(((Settings*)0)->stageOptions) + sizeof(((Settings*)0)->fighterMechanics)
            + sizeof(((Settings*)0)->inputViewerOpts.threatRange)
            + sizeof(((Settings*)0)->inputViewerOpts.threatTrigger) + sizeof(((Settings*)0)->fighterKits)
    };
    TM_STATIC_ASSERT(kV1SessionBytes == 176, tm_v1_session_bytes_exact);
    TM_STATIC_ASSERT(static_cast<u32>(kV1SessionBytes) <= static_cast<u32>(kV1SessionCap), tm_v1_session_buf_fits);

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void copySessionFields(Settings& s, u8* buf, bool toBuf)
    {
        u8* p = reinterpret_cast<u8*>(&s);
        u32 pos = 0;
        for (int i = 0; i < kSessionCount; i++)
        {
            u32 n = kSessionOnly[i].size;
            if (pos + n <= kV1SessionCap)
            {
                memcpy(toBuf ? (buf + pos) : (p + kSessionOnly[i].offset),
                       toBuf ? (p + kSessionOnly[i].offset) : (buf + pos), n);
                pos += n;
            }
        }
    }

    static void startSave();

    // The settings as saved, with active scenario overrides projected back to
    // the pre-preset snapshot and session-only fields zeroed.
    static void savedView(Settings& out)
    {
        memcpy(&out, &main::settings(), sizeof(Settings));
        main::extraScenarioSavedView(out);
        u8* p = reinterpret_cast<u8*>(&out);
        for (int i = 0; i < kSessionCount; i++)
        {
            memset(p + kSessionOnly[i].offset, 0, kSessionOnly[i].size);
        }
    }

    // Builds the file in s_file; returns its size (0 if it does not fit) and
    // the checksum of its areas, which is what "changed" compares.
    static u32 build(u32& view)
    {
        if (s_file == NULL)
        {
            return 0;
        }
        Settings saved;
        savedView(saved);
        memset(s_file, 0, kFileCap);
        FileHeader* h = reinterpret_cast<FileHeader*>(s_file);
        SettingsHead* head = reinterpret_cast<SettingsHead*>(s_file + sizeof(FileHeader));
        u32 at = sizeof(FileHeader) + sizeof(SettingsHead);
        u16 count = 0;
        // Mask the Lab Menu open counter out of the dirty-check view so opening
        // and closing the menu without editing a setting never triggers an SD
        // save or locked-card toast; still persist the real bits on real saves.
        u8 rawFlags = saved.osdPresets.flags;
        saved.osdPresets.flags = static_cast<u8>(rawFlags & ~main::kOsdFlagOnboardMask);
        u32 n = writeAreas(s_file + at, kFileCap - at, at, reinterpret_cast<const u8*>(&saved), kAllAreas, count);
        if (n == 0)
        {
            return 0;
        }
        view = checksum(s_file + at, n);
        if (rawFlags != saved.osdPresets.flags)
        {
            saved.osdPresets.flags = rawFlags;
            writeAreas(s_file + at, kFileCap - at, at, reinterpret_cast<const u8*>(&saved), kAllAreas, count);
        }
        head->areaCount = count;
        head->layout = main::kSettingsVersion;
        h->magic = kSettingsMagic;
        h->format = kSettingsFormat;
        h->headerSize = sizeof(FileHeader);
        h->size = at + n;
        return at + n;
    }

    static u32 currentView()
    {
        u32 view = 0;
        build(view);
        return view;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    struct AreaGenUsed {
        u8 id;
        u8 gen;
        u8 used;
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool finishSettingsLoad(Settings& s, bool migrateWolf)
    {
        bool migrated = false;
        if (migrateWolf && s.stageOptions.wolfFlashGuide != main::kWolfFlashOff)
        {
            s.inputViewerOpts.fighterTechOverlay = 1u;
            s.stageOptions.wolfFlashGuide = main::kWolfFlashOff;
            migrated = true;
        }
        if (s.osd.timingBar >= main::kTimingBarCount)
        {
            s.osd.timingBar = main::kTimingBarOff;
            migrated = true;
        }
        copySessionFields(s, s_file + kFileCap, false);
        ui::clampSettings();
        main::sanitizeSettings(s);
        s.osd.preset = ui::matchOsdPresetForMask(ui::homeLabOsdMask(s), s.osdPresets);
        return migrated;
    }

    static bool isSilentForceUpgrade(const SettingsHead* head, const AreaEntry* entries, const AreaStats& stats)
    {
        static const AreaGenUsed kSilentGrow[] = {
            {kAreaGeneral, 1, static_cast<u8>(offsetof(main::GeneralSettings, comboCounter))},
            {kAreaControls, 1, static_cast<u8>(offsetof(main::ControlSettings, drillSuccessSound))},
            {kAreaControls, 1, static_cast<u8>(offsetof(main::ControlSettings, hideShortReplays))},
            {kAreaOsd, 1, static_cast<u8>(offsetof(main::OsdSettings, colorblindMode))},
            {kAreaOsd, 1, static_cast<u8>(offsetof(main::OsdSettings, suggestedOsds))},
            {kAreaRecording, 1, static_cast<u8>(offsetof(main::RecordingSettings, respawnAutoDrop))},
            {kAreaOsdPresets, 1, static_cast<u8>(offsetof(main::OsdPresetsSettings, movementFxStyle))},
            {kAreaOsdPresets, 1, static_cast<u8>(offsetof(main::OsdPresetsSettings, rarOsd))},
            {kAreaOsdPresets, 1, static_cast<u8>(offsetof(main::OsdPresetsSettings, flags))},
            {kAreaStageOptions, 1, static_cast<u8>(offsetof(main::StageOptionsSettings, wolfFlashGuide))},
            {kAreaStageOptions, 1, static_cast<u8>(offsetof(main::StageOptionsSettings, ledgeGrabBox))},
            {kAreaStageOptions, 1, static_cast<u8>(offsetof(main::StageOptionsSettings, labItemChoice))},
            {kAreaStageOptions, 1, static_cast<u8>(offsetof(main::StageOptionsSettings, kirbyCopyHat))},
            {kAreaInputViewer, 1, static_cast<u8>(offsetof(main::InputViewerSettings, moveFrameData))},
            {kAreaInputViewer, 1, static_cast<u8>(offsetof(main::InputViewerSettings, fighterTechOverlay))},
            {kAreaInputViewer, 1, static_cast<u8>(offsetof(main::InputViewerSettings, threatRange))},
            {kAreaComboTrainer, 3, static_cast<u8>(offsetof(main::ComboTrainerSettings, meterNumbers))},
        };
        u32 mask = 0u;
        u8 silentGrown = 0;
        bool quickOnly = head->areaCount >= 1 && head->areaCount <= 5 && stats.copied == head->areaCount;
        for (u16 i = 0; i < head->areaCount; i++)
        {
            const AreaEntry& e = entries[i];
            u8 id = e.id;
            u32 bit = id < 32u ? areaBit(id) : 0u;
            if ((mask & bit) == 0u)
            {
                for (u32 k = 0; k < sizeof(kSilentGrow) / sizeof(kSilentGrow[0]); k++)
                {
                    if (e.id == kSilentGrow[k].id && e.generation == kSilentGrow[k].gen
                        && e.used == kSilentGrow[k].used)
                    {
                        silentGrown++;
                        break;
                    }
                }
            }
            mask |= bit;
            if (id != kAreaGeneral && id != kAreaDisplay && id != kAreaOsd && id != kAreaCpu
                && id != kAreaOsdPresets)
            {
                quickOnly = false;
            }
        }
        if (stats.grown != 0 && silentGrown != stats.grown)
        {
            return false;
        }
        if (quickOnly)
        {
            const u32 kBase3 = areaBit(kAreaGeneral) | areaBit(kAreaDisplay) | areaBit(kAreaOsd);
            const u32 kOpt = areaBit(kAreaCpu) | areaBit(kAreaOsdPresets);
            bool quickOk = (mask & kOpt) != 0u
                               ? ((mask & kBase3) == kBase3 && (mask & ~(kBase3 | kOpt)) == 0u)
                               : ((mask & areaBit(kAreaOsd)) != 0u);
            if (quickOk)
            {
                return true;
            }
        }
        u8 missingNew = static_cast<u8>(((mask & areaBit(kAreaOsdPresets)) != 0u ? 0 : 1)
                                        + ((mask & areaBit(kAreaDrillOsds)) != 0u ? 0 : 1)
                                        + ((mask & areaBit(kAreaInputViewer)) != 0u ? 0 : 1)
                                        + ((mask & areaBit(kAreaFighterKits)) != 0u ? 0 : 1)
                                        + ((mask & areaBit(kAreaReplayControls)) != 0u ? 0 : 1)
                                        + ((mask & areaBit(kAreaInputHistory)) != 0u ? 0 : 1));
        return stats.reset == missingNew && (stats.reset > 0 || stats.grown > 0);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void load()
    {
        if (s_file == NULL)
        {
            return;
        }
        DualSlotLoad res;
        s_driver.load(kSpec, res);
        if (res.buf != NULL)
        {
            memcpy(s_file, res.buf, res.size);
            freeReadBuffer(res.buf, kOk, 0);
        }
        TM_LOG("storage: settings files: a %s (%u), b %s (%u)\n", resultText(res.results[0]), res.seqs[0],
               resultText(res.results[1]), res.seqs[1]);
        s_state->slot = res.nextSlot;
        s_state->sequence = res.sequence;
        if (res.best < 0)
        {
            if (res.damaged)
            {
                notice(kNoticeError, "Lab settings file damaged: defaults used");
            }
            return;
        }
        if (res.newer)
        {
            s_state->newerOnCard = 1;
            notice(kNoticeWarn, "Lab settings are from a newer version: not used");
            return;
        }
        int best = res.best;
        // Defaults first (the block was just reset or holds this session's
        // values; the file's areas replace them, the session-only fields stay).
        Settings& s = main::settings();
        const FileHeader* h = reinterpret_cast<const FileHeader*>(s_file);
        const SettingsHead* head = reinterpret_cast<const SettingsHead*>(s_file + sizeof(FileHeader));
        if (head->layout > main::kSettingsVersion)
        {
            s_state->newerOnCard = 1;
            TM_LOG("storage: settings layout %u newer than %u: not used\n", head->layout, main::kSettingsVersion);
            notice(kNoticeWarn, "Lab settings are from a newer version: not used");
            return;
        }
        copySessionFields(s, s_file + kFileCap, true);
        if (head->layout < main::kSettingsVersion)
        {
            // Keep the valid v1 save intact in s_file and compute which areas
            // changed generation or used size vs current v2 so the modal can
            // offer Reset All, Reset Affected, or Keep My Settings.
            s_v1FileSize = h->size;
            s_v1UnchangedMask = 0;
            s_v1Affected = 0;

            u32 tableOff = sizeof(FileHeader) + sizeof(SettingsHead);
            const AreaEntry* oldTable = reinterpret_cast<const AreaEntry*>(s_file + tableOff);
            for (int id = 1; id <= kAreaLast; id++)
            {
                u8 refGen = 0;
                u16 refUsed = 0;
                if (!areaMeta(id, refGen, refUsed))
                {
                    continue;
                }
                bool same = false;
                for (u16 o = 0; o < head->areaCount; o++)
                {
                    if (oldTable[o].id == static_cast<u16>(id))
                    {
                        same = (oldTable[o].generation == refGen && oldTable[o].used == refUsed);
                        break;
                    }
                }
                if (same)
                {
                    s_v1UnchangedMask |= areaBit(id);
                }
                else
                {
                    s_v1Affected++;
                }
            }
            s_v1Pending = true;
            TM_LOG("storage: settings layout %u older than %u (%d areas affected): upgrade modal pending\n",
                   head->layout, main::kSettingsVersion, s_v1Affected);
            return;
        }
        AreaStats stats;
        if (!readAreas(s_file, h->size, sizeof(FileHeader) + sizeof(SettingsHead), head->areaCount,
                       reinterpret_cast<u8*>(&s), kAllAreas, stats))
        {
            notice(kNoticeError, "Lab settings file damaged: defaults used");
            return;
        }
        const AreaEntry* entries =
            reinterpret_cast<const AreaEntry*>(s_file + sizeof(FileHeader) + sizeof(SettingsHead));
        bool legacyEnumLayout = false;
        bool preFighterTechOverlay = true;
        u32 areaMask = 0u;
        static const AreaGenUsed kLegacyEnumCutoff[] = {
            {kAreaGeneral, 1, static_cast<u8>(sizeof(main::GeneralSettings))},
            {kAreaOsd, 1, static_cast<u8>(sizeof(main::OsdSettings))},
            {kAreaOsdPresets, 1, static_cast<u8>(sizeof(main::OsdPresetsSettings))},
            {kAreaStageOptions, 1, static_cast<u8>(offsetof(main::StageOptionsSettings, labItemChoice))},
            {kAreaComboTrainer, 3, static_cast<u8>(sizeof(main::ComboTrainerSettings))},
            {kAreaInputViewer, 1, static_cast<u8>(offsetof(main::InputViewerSettings, fighterTechOverlay))},
        };
        for (u16 i = 0; i < head->areaCount; i++)
        {
            const AreaEntry& e = entries[i];
            if (e.id < 32u)
            {
                areaMask |= areaBit(e.id);
            }
            if (e.id == kAreaInputViewer && e.generation == 1
                && e.used > offsetof(main::InputViewerSettings, fighterTechOverlay))
            {
                preFighterTechOverlay = false;
            }
            for (u32 k = 0; k < sizeof(kLegacyEnumCutoff) / sizeof(kLegacyEnumCutoff[0]); k++)
            {
                if (e.id == kLegacyEnumCutoff[k].id
                    && (e.generation < kLegacyEnumCutoff[k].gen
                        || (e.generation == kLegacyEnumCutoff[k].gen && e.used < kLegacyEnumCutoff[k].used)))
                {
                    legacyEnumLayout = true;
                    break;
                }
            }
        }
        if ((head->areaCount > 5 && (areaMask & areaBit(kAreaInputViewer)) == 0u)
            || s.display.hitboxColorMode == 3u || s.display.hitboxColorMode == 4u
            || (s.display.diVectorMode >= 4u && s.display.diVectorMode <= 9u))
        {
            legacyEnumLayout = true;
        }
        bool enumMigrated = false;
        if (legacyEnumLayout)
        {
            // Remap legacy pre-pre4 v2 enum layouts once before clamp/sanitize.
            static const u8 kOldTimingToNew[5] = {
                main::kTimingBarOff, main::kTimingBarOff, main::kTimingBarLCancel,
                main::kTimingBarWavedash, main::kTimingBarOff
            };
            if (s.osd.timingBar < 5u)
            {
                u8 mapped = kOldTimingToNew[s.osd.timingBar];
                if (mapped != s.osd.timingBar)
                {
                    s.osd.timingBar = mapped;
                    enumMigrated = true;
                }
            }
            if (s.display.hitboxColorMode == 3u || s.display.hitboxColorMode == 4u)
            {
                s.display.hitboxColorMode = static_cast<u8>(s.display.hitboxColorMode - 2u);
                s.inputViewerOpts.hitboxArrows = main::kStudyAlways;
                enumMigrated = true;
            }
            if (s.display.diVectorMode >= 1u && s.display.diVectorMode <= 9u)
            {
                s.display.diVectorMode = s.display.diVectorMode == 8u
                                             ? static_cast<u8>(main::kDiGuideSurvival)
                                             : (s.display.diVectorMode == 9u ? static_cast<u8>(main::kDiGuideAll)
                                                                             : static_cast<u8>(main::kDiGuideOff));
                enumMigrated = true;
            }
            if ((s.comboTrainer.enabledMeters & 0x80u) != 0u)
            {
                s.comboTrainer.meterNumbers = main::kStudyAlways;
                enumMigrated = true;
            }
        }
        if (finishSettingsLoad(s, preFighterTechOverlay))
        {
            enumMigrated = true;
        }
        TM_LOG("storage: settings loaded from %s (save %u, layout %u): %u areas, %u with new fields, %u at defaults, "
               "%u unknown\n",
               kSpec.names[best], h->sequence, head->layout, stats.copied, stats.grown, stats.reset, stats.skipped);
        if (isSilentForceUpgrade(head, entries, stats))
        {
            s_state->force = 1;
        }
        else if (stats.grown + stats.reset > 0)
        {
            if (enumMigrated)
            {
                s_state->force = 1;
            }
            notice(kNoticeWarn, "Lab settings from an older version: new ones at defaults");
        }
        else if (enumMigrated)
        {
            s_state->force = 1;
        }
    }

    static void clearV1()
    {
        s_v1Pending = false;
        s_v1Affected = 0;
        s_v1UnchangedMask = 0;
        s_v1FileSize = 0;
    }

    void settingsAttach(u8* block)
    {
        s_state = blockState(block);
        s_driver.resetOnAttach();
        s_again = false;
        clearV1();
        if (s_state == NULL)
        {
            return;
        }
        ensureFileBuf();
        if (s_state->magic == kStateMagic)
        {
            return;
        }
        if (s_file == NULL)
        {
            return;
        }
        memset(s_state, 0, sizeof(State));
        s_state->magic = kStateMagic;
        s_state->slot = 1;
        TM_LOG("storage: card %s, %s\n", cardInserted() ? "inserted" : "not inserted", cardLocked() ? "locked" : "writable");
        load();
        if (!s_v1Pending)
        {
            s_state->baseline = currentView();
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool settingsUpgradePending()
    {
        return s_v1Pending;
    }

    int settingsUpgradeAffectedCount()
    {
        return s_v1Affected;
    }

    void settingsUpgradeApply(int choice)
    {
        if (!s_v1Pending || s_state == NULL || s_file == NULL)
        {
            s_v1Pending = false;
            return;
        }
        if (choice < kUpgradeResetAll || choice >= kUpgradeChoiceCount)
        {
            choice = kUpgradeResetAll;
        }
        Settings& s = main::settings();
        main::resetSettings();
        const SettingsHead* head = reinterpret_cast<const SettingsHead*>(s_file + sizeof(FileHeader));
        if (choice == kUpgradeResetAffected || choice == kUpgradeKeepMine)
        {
            u32 mask = choice == kUpgradeResetAffected ? s_v1UnchangedMask : kAllAreas;
            AreaStats stats;
            if (!readAreas(s_file, s_v1FileSize, sizeof(FileHeader) + sizeof(SettingsHead), head->areaCount,
                           reinterpret_cast<u8*>(&s), mask, stats))
            {
                main::resetSettings();
            }
        }
        finishSettingsLoad(s, true);

        clearV1();

        TM_LOG("storage: v1 -> v2 upgrade choice %d applied (from save %u)\n", choice, s_state->sequence);
        s_state->force = 1;
        s_state->baseline = currentView();
        notice(kNoticeOk, choice == kUpgradeResetAll ? "Settings reset to v2 defaults"
                                                     : (choice == kUpgradeResetAffected
                                                            ? "Updated changed settings to v2"
                                                            : "Kept compatible settings (v2)"));
        startSave();
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    static void commitSavedState(u8 slot, u32 sequence)
    {
        s_state->slot = slot;
        s_state->sequence = sequence;
        s_state->baseline = s_pendingView;
        s_state->force = 0;
    }

    static void noticeNotSaved(u32 kind, int r)
    {
        notice(kind, "Lab settings not saved: %s", resultText(r));
    }

    static void startSave()
    {
        if (s_file == NULL || s_state == NULL || s_v1Pending)
        {
            return;
        }
        if (s_state->newerOnCard)
        {
            TM_LOG("storage: settings not saved: newer format on the card\n");
            return;
        }
        u32 view = 0;
        u32 size = build(view);
        if (size == 0)
        {
            // Not expected (areas.cpp checks the largest file against the
            // cap at build time), but never a silent skip.
            TM_LOG("storage: settings not saved: the file does not fit in %d bytes\n", static_cast<int>(kFileCap));
            return;
        }
        if (!s_state->force && view == s_state->baseline)
        {
            return;
        }
        int w = writable();
        if (w != kOk)
        {
            noticeNotSaved(kNoticeError, w);
            return;
        }
        FileHeader* h = reinterpret_cast<FileHeader*>(s_file);
        h->sequence = nextSequence(s_state->sequence);
        h->checksum = checksum(s_file + kChecksumFrom, size - kChecksumFrom);
        s_pendingView = view;
        u8 slot = static_cast<u8>(s_state->slot ^ 1);
        bool wasBusy = s_driver.busy();
        if (wasBusy || !s_driver.beginWrite(kSpec.names[slot], slot, h->sequence, s_file, size, false))
        {
            if (wasBusy)
            {
                s_again = true;
            }
            noticeNotSaved(kNoticeWarn, kBusy);
            return;
        }
    }

    void settingsMenuClosed()
    {
        if (s_state == NULL || s_v1Pending)
        {
            return;
        }
        if (s_driver.active())
        {
            s_again = true;
            return;
        }
        startSave();
    }

    void settingsReset()
    {
        if (s_state != NULL)
        {
            s_state->force = 1;
        }
    }

    void settingsUpdate()
    {
        int ev = s_driver.poll();
        if (ev == DualSlotFile::kPollNone)
        {
            return;
        }
        if (ev == DualSlotFile::kPollWriteDone)
        {
            if (s_driver.result() == kOk)
            {
                commitSavedState(s_driver.slot(), s_driver.sequence());
                TM_LOG("storage: settings saved to %s (save %u, %u bytes)\n", kSpec.names[s_driver.slot()],
                       s_driver.sequence(), s_driver.size());
            }
            else
            {
                TM_LOG("storage: settings save to %s failed: status %d\n", kSpec.names[s_driver.slot()],
                       s_driver.status());
                noticeNotSaved(kNoticeError, s_driver.result());
            }
        }
        if (s_again)
        {
            s_again = false;
            startSave();
        }
    }

    void settingsDetach()
    {
        if (s_v1Pending && s_state != NULL)
        {
            // Match ended before the player resolved the v1 modal: prompt again next match.
            s_state->magic = 0;
        }
        clearV1();
        if (!s_driver.active())
        {
            s_driver.poll();
        }
        int r = kOk;
        bool flushedAgain = false;
        while (s_driver.active() || (!flushedAgain && s_again))
        {
            if (!s_driver.active())
            {
                flushedAgain = true;
                s_again = false;
                if (r != kOk || s_driver.stale() || s_state == NULL || s_state->magic != kStateMagic || s_file == NULL)
                {
                    break;
                }
                startSave();
                if (!s_driver.active())
                {
                    break;
                }
            }
            s_driver.finish();
            r = s_driver.result();
            if (r == kOk && s_state != NULL)
            {
                commitSavedState(s_driver.slot(), s_driver.sequence());
            }
            TM_LOG("storage: settings write finished at detach: %s (status %d)\n", resultText(r), s_driver.status());
        }
        s_again = false;
#ifdef __MWERKS__
        freeWriteBuffer(s_file, s_driver.stale() ? kBusy : r);
#endif
    }
}
}
