#include "menu/quick_setup.h"

#include <cstdio>
#include <gf/gf_pad_status.h>
#include <stddef.h>
#include <string.h>

#include "main/cpu/actions.h"
#include "main/cpu/cpu_settings.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/ui/osd.h"
#include "main/ui/osd_place.h"
#include "main/ui/style.h"
#include "menu/bests_file.h"
#include "menu/game/select.h"
#include "menu/menu_strings.h"
#include "menu/menu_ui.h"
#include "menu/services.h"
#include "menu/session.h"
#include "menu/sound.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_map.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"

namespace tm {
namespace menu {
namespace quickSetup {
    using main::DisplaySettings;
    using main::GeneralSettings;
    using main::OsdPresetsSettings;
    using main::OsdSettings;
    using main::Settings;
    using storage::AreaEntry;
    using storage::FileHeader;
    using storage::SettingsHead;

    enum {
        kGeneralUsed = sizeof(GeneralSettings),
        kDisplayUsed = sizeof(DisplaySettings),
        kOsdUsed = sizeof(OsdSettings),
        kOsdPresetsUsed = sizeof(OsdPresetsSettings),
        kCpuTechOsdOff = offsetof(main::CpuSettings, options.techTrackerOsd),
        kAreaGen = 1,
        kCpuAreaGen = 2,
        kStickDeadZone = 40,
        kVisibleRows = 9,
        kRepeatStart = ui::style::kRepeatStart,
        kRepeatEvery = ui::style::kRepeatEvery
    };
    TM_STATIC_ASSERT(kGeneralUsed == 16, tm_osd_quick_general_used_bytes);
    TM_STATIC_ASSERT(kDisplayUsed == sizeof(main::DisplaySettings), tm_osd_quick_display_used_bytes);
    TM_STATIC_ASSERT(kOsdUsed == 32, tm_osd_quick_used_bytes);
    TM_STATIC_ASSERT(kOsdPresetsUsed == 16, tm_osd_quick_presets_used_bytes);

    enum LabelGroup {
        kLblNone = 0,
        kLblPresets = 1,
        kLblPositions = 2,
        kLblStyles = 3,
        kLblWho = 4,
        kLblTiming = 5,
        kLblSparkle = 6
    };

    enum StatusNoteId {
        kNoteDefault = 0,
        kNoteNewer = 1,
        kNoteOlder = 2,
        kNoteConfirmReset = 3,
        kNoteResetSettings = 4,
        kNoteResetBests = 5,
        kNoteResetAll = 6,
        kNoteSaveFailed = 7
    };

#ifndef __MWERKS__
    static const char* const kPresets[] = {
        "Off", "Essentials", "Movement", "Defense", "Custom 1", "Custom 2", "Custom 3", "Custom"
    };
    static const char* const kPositions[] = {"Sides", "HUD", "Top Left", "Top Right"};
    static const char* const kStyles[] = {"Bare Text", "Smoked", "Solid"};
    static const char* const kWho[] = {"Off", "P1", "CPU", "Both"};
    static const char* const kTiming[] = {"Off", "L-Cancel", "Wavedash"};
    static const char* const kSparkle[] = {"Off", "Perfect Wavedash", "Short Hop", "Both"};
    static const char* const kStatusNotes[] = {
        "Saves to SD on exit",
        "Newer save on SD: read-only",
        "Older save on SD: upgrade in match",
        "Press again to confirm reset.",
        "Settings reset (PBs & recordings kept).",
        "Personal Bests cleared (recordings kept).",
        "Settings & Personal Bests reset."
    };
    static const char kSubHelp[] = "Toggle Drill Auto OSDs, Max OSDs, or individual Lab OSDs.";
    TM_STATIC_ASSERT(sizeof(kPresets) / sizeof(kPresets[0]) == main::kOsdPresetCount, tm_osd_quick_presets_len);
    TM_STATIC_ASSERT(sizeof(kPositions) / sizeof(kPositions[0]) == osd::kPositionCount, tm_osd_quick_pos_len);
    TM_STATIC_ASSERT(sizeof(kStyles) / sizeof(kStyles[0]) == main::kOsdStyleCount, tm_osd_quick_styles_len);
    TM_STATIC_ASSERT(sizeof(kTiming) / sizeof(kTiming[0]) == main::kTimingBarCount, tm_osd_quick_timing_len);
    TM_STATIC_ASSERT(sizeof(kSparkle) / sizeof(kSparkle[0]) == main::kMovementFxCount, tm_osd_quick_sparkle_len);
#endif

    enum RowKind { kKindChoice = 0, kKindInt = 1, kKindToggle = 2, kKindSub = 3, kKindAction = 4 };
    enum DataSrc { kSrcOsd = 0, kSrcDisplay = 1, kSrcGeneral = 2, kSrcTechOsd = 3, kSrcNone = 4, kSrcExtraOsd = 5 };
    enum QuickView { kViewMain = 0, kViewAllOsds = 1, kViewResetData = 2, kViewCount = 3 };

#ifdef __MWERKS__
    struct QuickRow {
        u8 kind;
        u8 source;
        u8 offset;
        u8 minVal;
        u8 maxVal;
        u8 labels;
    };
#define TM_QROW(name, kind, src, off, lo, hi, lblEnum, lblPtr) {kind, src, off, lo, hi, lblEnum}
#else
    struct QuickRow {
        const char* name;
        u8 kind;
        u8 source;
        u8 offset;
        u8 minVal;
        u8 maxVal;
        const char* const* labels;
    };
#define TM_QROW(name, kind, src, off, lo, hi, lblEnum, lblPtr) {name, kind, src, off, lo, hi, lblPtr}
#endif

#define TM_QOFF(f) static_cast<u8>(offsetof(OsdSettings, f))
#define TM_DOFF(f) static_cast<u8>(offsetof(DisplaySettings, f))
#define TM_GOFF(f) static_cast<u8>(offsetof(GeneralSettings, f))

    // Quick Setup main view (8 zero-scroll controls; Frame Meter & Hitboxes stay in-match only).
    static const QuickRow kMainRows[] = {
        TM_QROW("OSD Preset",          kKindChoice, kSrcOsd,     TM_QOFF(preset),        0, main::kOsdPresetCount - 1,      kLblPresets,    kPresets),
        TM_QROW("OSD Position",        kKindChoice, kSrcOsd,     TM_QOFF(position),      0, osd::kPositionCount - 1,        kLblPositions,  kPositions),
        TM_QROW("OSD Style",           kKindChoice, kSrcOsd,     TM_QOFF(bgAlpha),       0, main::kOsdStyleCount - 1,       kLblStyles,     kStyles),
        TM_QROW("Input Viewer",        kKindChoice, kSrcDisplay, TM_DOFF(inputViewer),   0, 3,                              kLblWho,        kWho),
        TM_QROW("Input Timing Bar",    kKindChoice, kSrcOsd,     TM_QOFF(timingBar),   0, main::kTimingBarCount - 1,    kLblTiming,     kTiming),
        TM_QROW("Movement FX",         kKindChoice, kSrcOsd,     TM_QOFF(movementFx),   0, main::kMovementFxCount - 1,    kLblSparkle,    kSparkle),
        TM_QROW("All OSDs",            kKindSub,    kSrcNone,    kViewAllOsds,           0, 0,                              kLblNone,       NULL),
        TM_QROW("Reset Data",          kKindSub,    kSrcNone,    kViewResetData,         0, 0,                              kLblNone,       NULL)
    };

    static const QuickRow kSubRows[] = {
        TM_QROW("Drill Auto OSDs",     kKindToggle, kSrcOsd,     TM_QOFF(suggestedOsds),         0, 1,              kLblNone, NULL),
        TM_QROW("Max OSDs",            kKindInt,    kSrcOsd,     TM_QOFF(maxMessages),           1, osd::kPerPlayer, kLblNone, NULL),
        // Canonical OSD order matching osd_menu.cpp:108-131 (Core 0..9, Defense & Advanced 10..20).
        TM_QROW("Wavedash",            kKindToggle, kSrcOsd,     TM_QOFF(wavedash),              0, 1,              kLblNone, NULL),
        TM_QROW("L-Cancel",            kKindToggle, kSrcOsd,     TM_QOFF(lCancel),               0, 1,              kLblNone, NULL),
        TM_QROW("Fastfall",            kKindToggle, kSrcOsd,     TM_QOFF(fastfall),              0, 1,              kLblNone, NULL),
        TM_QROW("Ledgedash",           kKindToggle, kSrcOsd,     TM_QOFF(ledgedashInfo),         0, 1,              kLblNone, NULL),
        TM_QROW("Fighter Tech",        kKindToggle, kSrcTechOsd, 0,                              0, 1,              kLblNone, NULL),
        TM_QROW("Act OoS",             kKindToggle, kSrcOsd,     TM_QOFF(actOos),                0, 1,              kLblNone, NULL),
        TM_QROW("Shield Advantage",    kKindToggle, kSrcOsd,     TM_QOFF(frameAdvantage),        0, 1,              kLblNone, NULL),
        TM_QROW("Hit Advantage",       kKindToggle, kSrcOsd,     TM_QOFF(frameAdvantageOnHit),   0, 1,              kLblNone, NULL),
        TM_QROW("Act Out of Lag",      kKindToggle, kSrcOsd,     TM_QOFF(actOoLag),              0, 1,              kLblNone, NULL),
        TM_QROW("Act Out of Air",      kKindToggle, kSrcOsd,     TM_QOFF(actOoAirborne),         0, 1,              kLblNone, NULL),
        TM_QROW("Powershield",         kKindToggle, kSrcOsd,     TM_QOFF(powershield),           0, 1,              kLblNone, NULL),
        TM_QROW("SDI",                 kKindToggle, kSrcOsd,     TM_QOFF(sdi),                   0, 1,              kLblNone, NULL),
        TM_QROW("Act Out of Hitstun",  kKindToggle, kSrcOsd,     TM_QOFF(actOoHitstun),          0, 1,              kLblNone, NULL),
        TM_QROW("Tech Lockout",        kKindToggle, kSrcOsd,     TM_QOFF(lockoutTimers),         0, 1,              kLblNone, NULL),
        TM_QROW("Mash Out",            kKindToggle, kSrcOsd,     TM_QOFF(grabBreakout),          0, 1,              kLblNone, NULL),
        TM_QROW("Dashback",            kKindToggle, kSrcOsd,     TM_QOFF(dashback),              0, 1,              kLblNone, NULL),
        TM_QROW("RAR",                 kKindToggle, kSrcExtraOsd, 0,                             0, 1,              kLblNone, NULL),
        TM_QROW("B-Reverse & Wavebounce", kKindToggle, kSrcExtraOsd, 1,                          0, 1,              kLblNone, NULL),
        TM_QROW("JC & Pivot Grab",     kKindToggle, kSrcOsd,     TM_QOFF(jumpCancel),            0, 1,              kLblNone, NULL),
        TM_QROW("Boost Grab & DACUS",  kKindToggle, kSrcOsd,     TM_QOFF(boostGrab),             0, 1,              kLblNone, NULL),
        TM_QROW("Glide Toss & Items",  kKindToggle, kSrcOsd,     TM_QOFF(itemThrow),             0, 1,              kLblNone, NULL)
    };

#ifndef __MWERKS__
    static const char* const kMainHelp[] = {
        "Apply Off, Essentials, Movement, Defense, or Custom 1-3 OSDs.",
        "Where OSD notifications appear during matches.",
        "OSD card plate style: Bare Text, Smoked, or Solid.",
        "Live controller stick and button overlays.",
        "Top timing strip showing L-Cancel or Wavedash timing.",
        "Sparkle flash on frame-1 wavedash or short hop.",
        "Open Drill Auto OSDs, Max OSDs, and all 21 Lab OSDs.",
        "Reset Lab settings, Personal Bests, or all P+TMM data safely."
    };
#endif

    static const QuickRow kResetRows[] = {
        TM_QROW("Reset Settings",       kKindAction, kSrcNone, 0, 0, 0, kLblNone, NULL),
        TM_QROW("Reset Personal Bests", kKindAction, kSrcNone, 1, 0, 0, kLblNone, NULL),
        TM_QROW("Reset All P+TMM Data", kKindAction, kSrcNone, 2, 0, 0, kLblNone, NULL)
    };

#ifndef __MWERKS__
    static const char* const kResetHelp[] = {
        "Reset all Lab settings to defaults (keeps PBs & recordings).",
        "Clear all per-character Personal Bests (keeps settings & recordings).",
        "Reset settings and Personal Bests (exported recordings stay safe)."
    };
#endif
#undef TM_QROW
#undef TM_QOFF
#undef TM_DOFF
#undef TM_GOFF

    enum {
        kMainCount = static_cast<int>(sizeof(kMainRows) / sizeof(kMainRows[0])),
        kSubCount = static_cast<int>(sizeof(kSubRows) / sizeof(kSubRows[0])),
        kResetCount = static_cast<int>(sizeof(kResetRows) / sizeof(kResetRows[0]))
    };

    static const char* presetLabel(u32 idx)
    {
#ifdef __MWERKS__
        return menuStrNth(kMs_oq_presets, idx);
#else
        return kPresets[idx];
#endif
    }

    static const char* choiceLabel(const QuickRow& r, u8 v)
    {
#ifdef __MWERKS__
        static const u16 kLblOffs[7] = {
            0, kMs_oq_presets, kMs_oq_positions, kMs_oq_styles, kMs_oq_who, kMs_oq_timing, kMs_oq_sparkle
        };
        return (v <= r.maxVal && r.labels > 0 && r.labels < 7) ? menuStrNth(kLblOffs[r.labels], v) : "?";
#else
        return (v <= r.maxVal && r.labels != NULL) ? r.labels[v] : "?";
#endif
    }

    static const char* rowName(int view, int idx)
    {
#ifdef __MWERKS__
        static const u16 kViewNames[kViewCount] = {kMs_oq_mainNames, kMs_oq_subNames, kMs_oq_resetNames};
        return menuStrNth(kViewNames[view], static_cast<u32>(idx));
#else
        const QuickRow* rows = view == kViewAllOsds ? kSubRows : (view == kViewResetData ? kResetRows : kMainRows);
        return rows[idx].name;
#endif
    }

    static const char* statusNoteText(u8 id)
    {
        if (id == kNoteSaveFailed)
        {
            return "Could not save to SD card.";
        }
#ifdef __MWERKS__
        return menuStrNth(kMs_oq_statusNotes, id);
#else
        return kStatusNotes[id];
#endif
    }

    static const char* helpText(int view, int cursor)
    {
#ifdef __MWERKS__
        if (view == kViewMain && cursor >= 0 && cursor < kMainCount)
        {
            return menuStrNth(kMs_oq_mainHelp, static_cast<u32>(cursor));
        }
        if (view == kViewResetData && cursor >= 0 && cursor < kResetCount)
        {
            return menuStrNth(kMs_oq_resetHelp, static_cast<u32>(cursor));
        }
        return menuStr(kMs_oq_subHelp);
#else
        if (view == kViewMain && cursor >= 0 && cursor < kMainCount) return kMainHelp[cursor];
        if (view == kViewResetData && cursor >= 0 && cursor < kResetCount) return kResetHelp[cursor];
        return kSubHelp;
#endif
    }

    // Matches osd_menu.cpp::kToggleOffsets[20] (bits 0..18 in OsdSettings, bit 19 in techTrackerOsd).
    static const u8 kPresetOffsets[19] = {
        static_cast<u8>(offsetof(OsdSettings, wavedash)),
        static_cast<u8>(offsetof(OsdSettings, lCancel)),
        static_cast<u8>(offsetof(OsdSettings, ledgedashInfo)),
        static_cast<u8>(offsetof(OsdSettings, actOos)),
        static_cast<u8>(offsetof(OsdSettings, frameAdvantage)),
        static_cast<u8>(offsetof(OsdSettings, frameAdvantageOnHit)),
        static_cast<u8>(offsetof(OsdSettings, dashback)),
        static_cast<u8>(offsetof(OsdSettings, powershield)),
        static_cast<u8>(offsetof(OsdSettings, actOoLag)),
        static_cast<u8>(offsetof(OsdSettings, actOoAirborne)),
        static_cast<u8>(offsetof(OsdSettings, actOoHitstun)),
        static_cast<u8>(offsetof(OsdSettings, jumpCancel)),
        static_cast<u8>(offsetof(OsdSettings, fastfall)),
        static_cast<u8>(offsetof(OsdSettings, boostGrab)),
        static_cast<u8>(offsetof(OsdSettings, sdi)),
        static_cast<u8>(offsetof(OsdSettings, lockoutTimers)),
        static_cast<u8>(offsetof(OsdSettings, comboCounter)),
        static_cast<u8>(offsetof(OsdSettings, grabBreakout)),
        static_cast<u8>(offsetof(OsdSettings, itemThrow))
    };
    static const u32 kPresetMasks[4] = {
        0x00000u, // Off (0, leftmost default)
        0x0003Fu, // Essentials (1)
        0x83B47u, // Movement (2, includes P+ Tech OSD bit 19)
        0x2C498u  // Defense (3)
    };

    static OsdPresetsSettings s_osdPresets;

    static bool quickPresetSelectable(int p)
    {
        if (p < main::kOsdPresetOff || p >= main::kOsdPresetCustom)
        {
            return false;
        }
        if (p < main::kOsdPresetCustom1)
        {
            return true;
        }
        return (s_osdPresets.customMask[p - main::kOsdPresetCustom1] & main::kOsdCustomSavedBit) != 0u;
    }

    static int quickPresetMax()
    {
        for (int p = main::kOsdPresetCustom3; p >= main::kOsdPresetCustom1; p--)
        {
            if (quickPresetSelectable(p))
            {
                return p;
            }
        }
        return main::kOsdPresetDefense;
    }

    static u8 recomputeQuickPreset(const QuickSetupData& d)
    {
        u32 mask = 0u;
        const u8* raw = reinterpret_cast<const u8*>(&d.osd);
        for (int i = 0; i < 19; i++)
        {
            if (raw[kPresetOffsets[i]] != 0) mask |= (1u << i);
        }
        if (d.techTrackerOsd != 0) mask |= (1u << 19);
        if (d.rarOsd != 0) mask |= (1u << 20);
        if (d.bReverseOsd != 0) mask |= (1u << 21);
        for (u8 p = 0; p < 4; p++)
        {
            if (mask == kPresetMasks[p]) return p;
        }
        for (int i = 0; i < main::kOsdCustomSlotCount; i++)
        {
            u32 cm = s_osdPresets.customMask[i];
            if ((cm & main::kOsdCustomSavedBit) != 0u && (cm & 0x3FFFFFu) == mask)
            {
                return static_cast<u8>(main::kOsdPresetCustom1 + i);
            }
        }
        return main::kOsdPresetCustom;
    }

    void defaultOsdSettings(OsdSettings& out)
    {
        memset(&out, 0, sizeof(out));
        out.position = osd::kPositionSides;
        out.advantageTolerance = 1;
        out.maxMessages = 3;
        out.bgColor = main::kDefaultOsdBgColor;
        out.bgAlpha = main::kDefaultOsdAlpha;
        out.menuAccent = main::kMenuAccentTeal;
        out.infoBgColor = main::kInfoBgDefault;
        out.infoBgAlpha = main::kInfoAlphaDefault;
        out.timingBar = main::kTimingBarOff;
        out.preset = main::kOsdPresetOff;
        out.movementFx = main::kMovementFxOff;
        out.colorblindMode = main::kColorblindOff;
        out.suggestedOsds = 1;
    }

    void defaultCpuSettings(main::CpuSettings& out)
    {
        memset(&out, 0, sizeof(out));
        out.options.control = cpu::kControlLab;
        out.options.counterGround = cpu::kGroundSpotdodge;
        out.options.counterAir = cpu::kAirJumpNeutral;
        out.options.counterShield = cpu::kShieldGrab;
        out.options.infiniteShields = cpu::kShieldsUntilHit;
        out.options.shieldHealth = cpu::kShieldFull;
        for (int i = 0; i < 4; i++)
        {
            out.options.techChance[i] = 25;
            out.options.getupChance[i] = 25;
        }
        out.options.advHit = 1;
        out.options.advGround = cpu::kGroundSpotdodge;
        out.options.advAir = cpu::kAirJumpNeutral;
        out.options.advShield = cpu::kShieldGrab;
        out.options.recovery = cpu::kRecoveryPPlusAi;
        out.options.autoLCancel = 1;
        out.options.shieldTiming = cpu::kShieldTimingFullMove;
    }

    void defaultQuickSetupData(QuickSetupData& out)
    {
        memset(&out, 0, sizeof(out));
        out.general.moveStaling = 1;
        out.general.ledgeHud = 0;
        out.general.ledgeGalint = 1;
        out.general.ledgePanel = 1;
        out.general.ledgeMaxFrames = 50;
        out.general.playerInfiniteShields = cpu::kShieldsUntilHit;
        out.display.hud = main::kMatchHudOn;
        out.display.models = 3;
        out.display.stageModel = 1;
        out.display.effects = 1;
        out.display.heatmapOpacity = 60;
        out.display.heatmapColorFrames = 5;
        defaultOsdSettings(out.osd);
        out.techTrackerOsd = 0;
    }

    static bool validAreaTable(const u8* file, u32 size, u32 tableOff, u16 count)
    {
        if (tableOff > size || count > storage::kMaxAreas || tableOff + count * sizeof(AreaEntry) > size)
        {
            return false;
        }
        const AreaEntry* entries = reinterpret_cast<const AreaEntry*>(file + tableOff);
        for (u16 i = 0; i < count; i++)
        {
            if (entries[i].offset > size || entries[i].used > size - entries[i].offset)
            {
                return false;
            }
        }
        return true;
    }

    struct AreaPatchSpec {
        u8 id;
        u8 generation;
        u16 used;
        const void* data;
    };

    static bool appendAreaEntry(u8* outFile, u32 outCap, AreaEntry* outEntries, u16& n, u32& at,
                                u8 id, u8 gen, u16 used, const void* src)
    {
        u32 room = (static_cast<u32>(used) + 3u) & ~3u;
        if (at + room > outCap) return false;
        outEntries[n].id = id;
        outEntries[n].generation = gen;
        outEntries[n].used = used;
        outEntries[n].offset = at;
        if (used > 0)
        {
            memcpy(outFile + at, src, used);
        }
        at += room;
        n++;
        return true;
    }

    static bool patchAreasInFile(const u8* inFile, u32 inSize, const AreaPatchSpec* patches, int patchCount,
                                 s8 techTrackerOsd, u8* outFile, u32 outCap, u32 nextSeq, u32& outSize)
    {
        outSize = 0;
        if (outFile == NULL || outCap < sizeof(FileHeader) + sizeof(SettingsHead))
        {
            return false;
        }
        u32 tableOff = sizeof(FileHeader) + sizeof(SettingsHead);
        memset(outFile, 0, outCap);
        FileHeader* oh = reinterpret_cast<FileHeader*>(outFile);
        SettingsHead* ohead = reinterpret_cast<SettingsHead*>(outFile + sizeof(FileHeader));

        bool seen[16];
        memset(seen, 0, sizeof(seen));
        u16 inCount = 0;
        const AreaEntry* inEntries = NULL;
        if (inFile != NULL && inSize > 0)
        {
            if (inSize < tableOff)
            {
                return false;
            }
            const SettingsHead* ihead = reinterpret_cast<const SettingsHead*>(inFile + sizeof(FileHeader));
            if (!validAreaTable(inFile, inSize, tableOff, ihead->areaCount))
            {
                return false;
            }
            inCount = ihead->areaCount;
            inEntries = reinterpret_cast<const AreaEntry*>(inFile + tableOff);
            for (u16 i = 0; i < inCount; i++)
            {
                for (int p = 0; p < patchCount; p++)
                {
                    if (inEntries[i].id == patches[p].id)
                    {
                        seen[p] = true;
                    }
                }
            }
        }

        u16 extra = 0;
        for (int p = 0; p < patchCount; p++)
        {
            if (!seen[p]) extra++;
        }
        u16 outCount = static_cast<u16>(inCount + extra);
        if (outCount > storage::kMaxAreas)
        {
            return false;
        }
        u32 at = tableOff + outCount * sizeof(AreaEntry);
        if (at > outCap)
        {
            return false;
        }
        AreaEntry* outEntries = reinterpret_cast<AreaEntry*>(outFile + tableOff);
        u16 n = 0;
        for (u16 i = 0; i < inCount; i++)
        {
            const AreaEntry& src = inEntries[i];
            int match = -1;
            for (int p = 0; p < patchCount; p++)
            {
                if (src.id == patches[p].id)
                {
                    match = p;
                    break;
                }
            }
            if (match >= 0)
            {
                const AreaPatchSpec& ps = patches[match];
                if (!appendAreaEntry(outFile, outCap, outEntries, n, at, ps.id, ps.generation, ps.used, ps.data))
                {
                    return false;
                }
            }
            else
            {
                u32 dstOff = at;
                if (!appendAreaEntry(outFile, outCap, outEntries, n, at, src.id, src.generation, src.used,
                                     inFile + src.offset))
                {
                    return false;
                }
                if (techTrackerOsd >= 0 && src.id == storage::kAreaCpu && src.generation == kCpuAreaGen
                    && src.used > kCpuTechOsdOff)
                {
                    outFile[dstOff + kCpuTechOsdOff] = static_cast<u8>(techTrackerOsd ? 1u : 0u);
                }
            }
        }
        for (int p = 0; p < patchCount; p++)
        {
            if (seen[p]) continue;
            const AreaPatchSpec& ps = patches[p];
            if (!appendAreaEntry(outFile, outCap, outEntries, n, at, ps.id, ps.generation, ps.used, ps.data))
            {
                return false;
            }
        }
        ohead->areaCount = n;
        ohead->layout = main::kSettingsVersion;
        oh->magic = storage::kSettingsMagic;
        oh->format = storage::kSettingsFormat;
        oh->headerSize = sizeof(FileHeader);
        oh->size = at;
        oh->sequence = nextSeq;
        oh->checksum = storage::checksum(outFile + storage::kChecksumFrom, at - storage::kChecksumFrom);
        outSize = at;
        return true;
    }

    bool patchQuickSetupAreasInFile(const u8* inFile, u32 inSize, const QuickSetupData& data, u8* outFile,
                                    u32 outCap, u32 nextSeq, u32& outSize)
    {
        bool hasCpuArea = false;
        bool hasPresetsArea = false;
        main::OsdPresetsSettings presetsDef;
        memset(&presetsDef, 0, sizeof(presetsDef));
        u32 tableOff = sizeof(FileHeader) + sizeof(SettingsHead);
        if (inFile != NULL && inSize >= tableOff)
        {
            const SettingsHead* ihead = reinterpret_cast<const SettingsHead*>(inFile + sizeof(FileHeader));
            if (validAreaTable(inFile, inSize, tableOff, ihead->areaCount))
            {
                const AreaEntry* inEntries = reinterpret_cast<const AreaEntry*>(inFile + tableOff);
                for (u16 i = 0; i < ihead->areaCount; i++)
                {
                    if (inEntries[i].id == storage::kAreaCpu && inEntries[i].generation == kCpuAreaGen)
                    {
                        hasCpuArea = true;
                    }
                    else if (inEntries[i].id == storage::kAreaOsdPresets && inEntries[i].generation == kAreaGen)
                    {
                        hasPresetsArea = true;
                        u32 n = inEntries[i].used < sizeof(presetsDef) ? inEntries[i].used : sizeof(presetsDef);
                        memcpy(&presetsDef, inFile + inEntries[i].offset, n);
                    }
                }
            }
        }
        main::CpuSettings cpuDef;
        AreaPatchSpec patches[5];
        patches[0].id = storage::kAreaGeneral;
        patches[0].generation = kAreaGen;
        patches[0].used = kGeneralUsed;
        patches[0].data = &data.general;
        patches[1].id = storage::kAreaDisplay;
        patches[1].generation = kAreaGen;
        patches[1].used = kDisplayUsed;
        patches[1].data = &data.display;
        patches[2].id = storage::kAreaOsd;
        patches[2].generation = kAreaGen;
        patches[2].used = kOsdUsed;
        patches[2].data = &data.osd;
        int patchCount = 3;
        if (!hasCpuArea && data.techTrackerOsd != 0)
        {
            defaultCpuSettings(cpuDef);
            cpuDef.options.techTrackerOsd = 1;
            patches[patchCount].id = storage::kAreaCpu;
            patches[patchCount].generation = kCpuAreaGen;
            patches[patchCount].used = static_cast<u16>(sizeof(main::CpuSettings));
            patches[patchCount].data = &cpuDef;
            patchCount++;
        }
        if (hasPresetsArea || data.rarOsd != 0 || data.bReverseOsd != 0)
        {
            presetsDef.rarOsd = data.rarOsd != 0 ? 1 : 0;
            presetsDef.bReverseOsd = data.bReverseOsd != 0 ? 1 : 0;
            patches[patchCount].id = storage::kAreaOsdPresets;
            patches[patchCount].generation = kAreaGen;
            patches[patchCount].used = kOsdPresetsUsed;
            patches[patchCount].data = &presetsDef;
            patchCount++;
        }
        return patchAreasInFile(inFile, inSize, patches, patchCount, data.techTrackerOsd, outFile, outCap, nextSeq,
                                outSize);
    }

    bool patchOsdAreaInFile(const u8* inFile, u32 inSize, const OsdSettings& osd, u8* outFile, u32 outCap,
                            u32 nextSeq, u32& outSize)
    {
        const AreaPatchSpec patch = {storage::kAreaOsd, kAreaGen, kOsdUsed, &osd};
        return patchAreasInFile(inFile, inSize, &patch, 1, -1, outFile, outCap, nextSeq, outSize);
    }

    // ---- Runtime state (menu module) ----

    static bool validateQuickSettings(const u8* buf, u32 size, u16)
    {
        const SettingsHead* head = reinterpret_cast<const SettingsHead*>(buf + sizeof(FileHeader));
        return validAreaTable(buf, size, sizeof(FileHeader) + sizeof(SettingsHead), head->areaCount);
    }

    static const storage::DualSlotSpec kSpec = {
        {"settings-a.bin", "settings-b.bin"},
        storage::kSettingsMagic,
        storage::kSettingsFormat,
        storage::kSettingsFormat,
        sizeof(FileHeader) + sizeof(SettingsHead),
        storage::kSettingsFileCap,
        validateQuickSettings
    };

    static storage::DualSlotFile s_driver;
    static u8* s_cardBuf = NULL;
    static u32 s_cardSize = 0;
    static u32 s_cardSeq = 0;
    static u8 s_cardSlot = 1;
    static bool s_hasCard = false;
    static bool s_newerOnCard = false;
    static bool s_olderLayoutOnCard = false;
    static bool s_needCardReload = false;

    static bool s_open = false;
    static u8 s_view = kViewMain;
    static u8 s_resetArmed = 0; // 0 = idle, 1..3 = Reset Data row 0..2 armed for confirm
    static bool s_dirty = false;
    static u32 s_type = gfPadType::GCC;
    static int s_cursor[kViewCount] = {0, 0, 0};
    static int s_scroll[kViewCount] = {0, 0, 0};
    static Repeat s_rep[4];
    static QuickSetupData s_data;
    static u8 s_statusNote = kNoteDefault;

    // Strict settings block validation guard (shared/block_layout.h).
    static Settings* liveSettings()
    {
        u8* block = services().settings();
        if (block == NULL)
        {
            return NULL;
        }
        Settings* s = reinterpret_cast<Settings*>(block + block::kSettings);
        if (s->magic == main::kSettingsMagic && s->version == main::kSettingsVersion && s->size == sizeof(Settings))
        {
            return s;
        }
        return NULL;
    }

    static void applyPresetMask(u8 preset)
    {
        if (!quickPresetSelectable(preset))
        {
            return;
        }
        u32 mask = preset < main::kOsdPresetCustom1
                       ? kPresetMasks[preset]
                       : (s_osdPresets.customMask[preset - main::kOsdPresetCustom1] & 0x3FFFFFu);
        u8* raw = reinterpret_cast<u8*>(&s_data.osd);
        for (int i = 0; i < 19; i++)
        {
            raw[kPresetOffsets[i]] = static_cast<u8>((mask >> i) & 1u);
        }
        s_data.techTrackerOsd = static_cast<s8>((mask >> 19) & 1u);
        s_data.rarOsd = static_cast<u8>((mask >> 20) & 1u);
        s_data.bReverseOsd = static_cast<u8>((mask >> 21) & 1u);
        if (mask != 0u)
        {
            Settings* live = liveSettings();
            if (live != NULL)
            {
                for (int i = 0; i < main::kDrillOsdSlotCount; i++)
                {
                    live->drillOsds.slots[i].mutedMask &= ~mask;
                }
            }
        }
    }

#pragma dont_inline on
    static void completeWrite(bool logFail)
    {
        if (s_driver.result() == storage::kOk)
        {
            s_cardSlot = s_driver.slot();
            s_cardSeq = s_driver.sequence();
            s_cardSize = s_driver.size();
            s_hasCard = (s_cardBuf != NULL);
            storage::State* st = storage::blockState(services().settings());
            if (st != NULL && st->magic == storage::kStateMagic)
            {
                st->slot = s_cardSlot;
                st->sequence = s_cardSeq;
                // Resident baseline hash now lags the card; force next match save so
                // reverting back to the old match settings is never skipped.
                st->force = 1;
            }
            TM_LOG("osdquick: saved to %s (save %u, %u bytes)\n", kSpec.names[s_cardSlot], s_cardSeq, s_cardSize);
        }
        else if (logFail)
        {
            TM_LOG("osdquick: save failed (status %d)\n", s_driver.status());
        }
    }
#pragma dont_inline reset

    static void finishPendingWrite()
    {
        if (s_driver.finish(s_cardBuf))
        {
            completeWrite(false);
        }
    }

#pragma dont_inline on
    static u8 readRowValue(const QuickRow& r);
    static void writeRowValue(const QuickRow& r, u8 v);

#pragma dont_inline on
    static void clampRows(const QuickRow* rows, int count)
    {
        for (int i = 0; i < count; i++)
        {
            const QuickRow& r = rows[i];
            if (r.kind == kKindSub || r.kind == kKindAction) continue;
            u8 v = readRowValue(r);
            if (r.kind == kKindToggle) v = v != 0 ? 1 : 0;
            else if (v < r.minVal) v = r.minVal;
            else if (v > r.maxVal) v = r.maxVal;
            writeRowValue(r, v);
        }
    }
#pragma dont_inline reset

    static void loadFromCardAndLive(bool metadataOnly = false)
    {
        finishPendingWrite();
        if (!metadataOnly)
        {
            defaultQuickSetupData(s_data);
            memset(&s_osdPresets, 0, sizeof(s_osdPresets));
            s_statusNote = kNoteDefault;
        }
        s_hasCard = false;
        s_cardSize = 0;
        s_cardSeq = 0;
        s_cardSlot = 1;
        s_newerOnCard = false;
        s_olderLayoutOnCard = false;
        s_needCardReload = false;
        if (s_driver.stale())
        {
            s_needCardReload = true;
        }
        else
        {
            if (s_cardBuf == NULL)
            {
                s_cardBuf = storage::allocWriteBuffer(storage::kSettingsFileCap);
            }

            storage::DualSlotLoad res;
            s_driver.load(kSpec, res);
            s_cardSlot = res.nextSlot;
            s_cardSeq = res.sequence;
            if (res.buf != NULL && s_cardBuf != NULL)
            {
                memcpy(s_cardBuf, res.buf, res.size);
                s_cardSize = res.size;
            }
            storage::freeReadBuffer(res.buf, storage::kOk, 0);

            if (res.newer)
            {
                s_newerOnCard = true;
                s_statusNote = kNoteNewer;
            }
            else if (res.best >= 0 && res.results[res.best] == storage::kOk && s_cardBuf != NULL)
            {
                const SettingsHead* head = reinterpret_cast<const SettingsHead*>(s_cardBuf + sizeof(FileHeader));
                if (head->layout > main::kSettingsVersion)
                {
                    s_newerOnCard = true;
                    s_statusNote = kNoteNewer;
                }
                else if (head->layout < main::kSettingsVersion)
                {
                    s_olderLayoutOnCard = true;
                    s_statusNote = kNoteOlder;
                }
                else
                {
                    s_hasCard = true;
                    if (!metadataOnly)
                    {
                        u32 tableOff = sizeof(FileHeader) + sizeof(SettingsHead);
                        const AreaEntry* entries = reinterpret_cast<const AreaEntry*>(s_cardBuf + tableOff);
                        struct LoadDst {
                            u8 id;
                            u16 maxBytes;
                            void* dst;
                        };
                        const LoadDst dsts[4] = {
                            {storage::kAreaGeneral, kGeneralUsed, &s_data.general},
                            {storage::kAreaDisplay, kDisplayUsed, &s_data.display},
                            {storage::kAreaOsd, kOsdUsed, &s_data.osd},
                            {storage::kAreaOsdPresets, kOsdPresetsUsed, &s_osdPresets}
                        };
                        bool legacyEnumLayout = false;
                        u32 areaMask = 0u;
                        for (u16 i = 0; i < head->areaCount; i++)
                        {
                            const AreaEntry& e = entries[i];
                            if (e.id < 32u)
                            {
                                areaMask |= storage::areaBit(e.id);
                            }
                            if ((e.id == storage::kAreaGeneral && e.generation == 1 && e.used < kGeneralUsed)
                                || (e.id == storage::kAreaOsd && e.generation == 1 && e.used < kOsdUsed)
                                || (e.id == storage::kAreaOsdPresets && e.generation == 1 && e.used < kOsdPresetsUsed)
                                || (e.id == storage::kAreaStageOptions && e.generation == 1
                                    && e.used < offsetof(main::StageOptionsSettings, labItemChoice))
                                || (e.id == storage::kAreaComboTrainer
                                    && (e.generation < 3
                                        || (e.generation == 3 && e.used < sizeof(main::ComboTrainerSettings))))
                                || (e.id == storage::kAreaInputViewer && e.generation == 1
                                    && e.used < offsetof(main::InputViewerSettings, fighterTechOverlay)))
                            {
                                legacyEnumLayout = true;
                            }
                            if (e.id == storage::kAreaCpu)
                            {
                                if (e.generation == kCpuAreaGen && e.used > kCpuTechOsdOff)
                                {
                                    s_data.techTrackerOsd = s_cardBuf[e.offset + kCpuTechOsdOff] != 0 ? 1 : 0;
                                }
                                continue;
                            }
                            if (e.generation != kAreaGen) continue;
                            for (int k = 0; k < 4; k++)
                            {
                                if (e.id == dsts[k].id)
                                {
                                    u32 n = e.used < dsts[k].maxBytes ? e.used : dsts[k].maxBytes;
                                    memcpy(dsts[k].dst, s_cardBuf + e.offset, n);
                                }
                            }
                        }
                        if ((head->areaCount > 5 && (areaMask & storage::areaBit(storage::kAreaInputViewer)) == 0u)
                            || s_data.display.hitboxColorMode == 3u || s_data.display.hitboxColorMode == 4u
                            || (s_data.display.diVectorMode >= 4u && s_data.display.diVectorMode <= 9u))
                        {
                            legacyEnumLayout = true;
                        }
                        if (legacyEnumLayout)
                        {
                            static const u8 kOldTimingToNew[5] = {
                                main::kTimingBarOff, main::kTimingBarOff, main::kTimingBarLCancel,
                                main::kTimingBarWavedash, main::kTimingBarOff
                            };
                            if (s_data.osd.timingBar < 5u)
                            {
                                s_data.osd.timingBar = kOldTimingToNew[s_data.osd.timingBar];
                            }
                            // Keep card read-only from CSS until match startup upgrades all 19 areas atomically.
                            s_olderLayoutOnCard = true;
                            s_statusNote = kNoteOlder;
                        }
                    }
                }
            }
        }
        if (metadataOnly)
        {
            return;
        }

        Settings* live = liveSettings();
        if (live != NULL)
        {
            memcpy(&s_data.general, &live->general, sizeof(s_data.general));
            memcpy(&s_data.display, &live->display, sizeof(s_data.display));
            memcpy(&s_data.osd, &live->osd, sizeof(s_data.osd));
            memcpy(&s_osdPresets, &live->osdPresets, sizeof(s_osdPresets));
            s_data.techTrackerOsd = live->cpu.options.techTrackerOsd != 0 ? 1 : 0;
        }
        s_data.rarOsd = s_osdPresets.rarOsd != 0 ? 1 : 0;
        s_data.bReverseOsd = s_osdPresets.bReverseOsd != 0 ? 1 : 0;
        if (s_data.osd.bgAlpha >= main::kOsdStyleCount)
        {
            s_data.osd.bgAlpha = main::kDefaultOsdAlpha;
        }
        if (s_data.osd.timingBar >= main::kTimingBarCount)
        {
            s_data.osd.timingBar = main::kTimingBarOff;
        }
        s_data.osd.comboCounter = 0;
        clampRows(kMainRows, kMainCount);
        clampRows(kSubRows, kSubCount);
        s_data.osd.preset = recomputeQuickPreset(s_data);
    }

    static void pushLive()
    {
        s_osdPresets.rarOsd = s_data.rarOsd != 0 ? 1 : 0;
        s_osdPresets.bReverseOsd = s_data.bReverseOsd != 0 ? 1 : 0;
        Settings* live = liveSettings();
        if (live != NULL)
        {
            memcpy(&live->general, &s_data.general, sizeof(live->general));
            memcpy(&live->display, &s_data.display, sizeof(live->display));
            memcpy(&live->osd, &s_data.osd, sizeof(live->osd));
            live->cpu.options.techTrackerOsd = s_data.techTrackerOsd ? 1 : 0;
            live->osdPresets.rarOsd = s_osdPresets.rarOsd;
            live->osdPresets.bReverseOsd = s_osdPresets.bReverseOsd;
        }
    }

    static bool flushChanges()
    {
        if (!s_dirty) return true;
        pushLive();

        if (s_newerOnCard || s_olderLayoutOnCard)
        {
            s_dirty = false;
            return false;
        }
        // Keep s_dirty set while an async write or stale SDIO job is in flight
        // so update()/detach() reloads card metadata (if needed) and flushes once idle.
        if (s_driver.busy() || s_needCardReload)
        {
            return true;
        }
        int w = storage::writable();
        if (w != storage::kOk)
        {
            TM_LOG("osdquick: not saved: %s\n", storage::resultText(w));
            return false;
        }
        u32 nextSeq = storage::nextSequence(s_cardSeq);
        u32 outSz = 0;
        u8* writeBuf = storage::allocWriteBuffer(storage::kSettingsFileCap);
        if (writeBuf == NULL)
        {
            TM_LOG("osdquick: not saved: %s\n", storage::resultText(storage::kNoMemory));
            return false;
        }
        const u8* baseCard = (s_hasCard && s_cardBuf != NULL) ? s_cardBuf : NULL;
        if (!patchQuickSetupAreasInFile(baseCard, baseCard != NULL ? s_cardSize : 0, s_data,
                                        writeBuf, storage::kSettingsFileCap, nextSeq, outSz))
        {
            storage::freeWriteBuffer(writeBuf, storage::kOk);
            TM_LOG("osdquick: patch failed\n");
            return false;
        }
        u8 slot = static_cast<u8>(s_cardSlot ^ 1);
        if (!s_driver.beginWrite(kSpec.names[slot], slot, nextSeq, writeBuf, outSz, true))
        {
            TM_LOG("osdquick: beginWrite failed\n");
            return false;
        }
        s_dirty = false;
        return true;
    }
#pragma dont_inline reset

    static const QuickRow* activeRows(int& outCount)
    {
        if (s_view == kViewAllOsds)
        {
            outCount = kSubCount;
            return kSubRows;
        }
        if (s_view == kViewResetData)
        {
            outCount = kResetCount;
            return kResetRows;
        }
        outCount = kMainCount;
        return kMainRows;
    }

    static void keepVisible(int view)
    {
        if (s_cursor[view] < s_scroll[view]) s_scroll[view] = s_cursor[view];
        if (s_cursor[view] >= s_scroll[view] + kVisibleRows) s_scroll[view] = s_cursor[view] - kVisibleRows + 1;
    }

    static bool rowEnabled(const QuickRow&)
    {
        return true;
    }

    static u8* rowValuePtr(const QuickRow& r)
    {
        switch (r.source)
        {
        case kSrcOsd: return reinterpret_cast<u8*>(&s_data.osd) + r.offset;
        case kSrcDisplay: return reinterpret_cast<u8*>(&s_data.display) + r.offset;
        case kSrcGeneral: return reinterpret_cast<u8*>(&s_data.general) + r.offset;
        case kSrcTechOsd: return reinterpret_cast<u8*>(&s_data.techTrackerOsd);
        case kSrcExtraOsd: return r.offset == 0 ? &s_data.rarOsd : &s_data.bReverseOsd;
        default: return NULL;
        }
    }

    static u8 quickOsdPosMap(u8 v)
    {
        return v < 2u ? static_cast<u8>(v ^ 1u) : v;
    }

    static u8 readRowValue(const QuickRow& r)
    {
        u8* p = rowValuePtr(r);
        if (p == NULL)
        {
            return 0;
        }
        if (r.source == kSrcTechOsd)
        {
            return *p ? 1 : 0;
        }
        if (r.source == kSrcOsd && r.offset == offsetof(OsdSettings, position))
        {
            return quickOsdPosMap(*p);
        }
        return *p;
    }

    static void writeRowValue(const QuickRow& r, u8 v)
    {
        u8* p = rowValuePtr(r);
        if (p != NULL)
        {
            if (r.source == kSrcTechOsd)
            {
                *p = v ? 1 : 0;
            }
            else if (r.source == kSrcOsd && r.offset == offsetof(OsdSettings, position))
            {
                *p = quickOsdPosMap(v);
            }
            else
            {
                *p = v;
            }
        }
    }

    static int activeIndividualOsdCount()
    {
        int n = (s_data.techTrackerOsd ? 1 : 0) + (s_data.rarOsd ? 1 : 0) + (s_data.bReverseOsd ? 1 : 0);
        const u8* raw = reinterpret_cast<const u8*>(&s_data.osd);
        for (int i = 0; i < 19; i++)
        {
            if (i != 16 && raw[kPresetOffsets[i]] != 0) n++;
        }
        return n;
    }

    static bool quickRowHighlighted(const QuickRow& r, u8 v)
    {
        if (r.kind == kKindSub || r.kind == kKindAction) return false;
        if (r.kind == kKindToggle)
        {
            return (r.source == kSrcOsd && r.offset == offsetof(OsdSettings, suggestedOsds)) ? (v == 0) : (v != 0);
        }
        if (r.source == kSrcOsd)
        {
            if (r.offset == offsetof(OsdSettings, preset)) return v != main::kOsdPresetAllOff;
            if (r.offset == offsetof(OsdSettings, position)) return v != 0;
            if (r.offset == offsetof(OsdSettings, bgAlpha)) return v != main::kDefaultOsdAlpha;
            if (r.offset == offsetof(OsdSettings, maxMessages)) return v != 3;
        }
        return v != 0;
    }

    static ui::style::ModalAnim s_anim;
    static u8 s_slideTick = 0;
    static u8 s_slideMax = 0;
    static s8 s_slideDir = 0;
    static u8 s_wallTapTick = 0;
    static u8 s_wallFlashTick = 0;
    static s8 s_wallDir = 0;

    static inline void startSlide(u8 frames, s8 dir)
    {
        s_slideTick = frames;
        s_slideMax = frames;
        s_slideDir = dir;
    }

    static inline bool isQuickPresetRow(const QuickRow& r)
    {
        return r.source == kSrcOsd && r.offset == offsetof(OsdSettings, preset);
    }

    static void triggerQuickWallTap(s8 dir)
    {
        s_wallTapTick = 5;
        s_wallFlashTick = 7;
        s_wallDir = dir;
        game::playMenuWallTap();
    }

#pragma dont_inline on
    static void adjustRow(const QuickRow& r, int delta, bool wrap = false)
    {
        if (r.kind == kKindSub || r.kind == kKindAction) return;
        if (s_newerOnCard || s_olderLayoutOnCard || !rowEnabled(r))
        {
            sound(game::kSoundError);
            return;
        }
        int cur = readRowValue(r);
        int next = cur;
        if (isQuickPresetRow(r))
        {
            if (wrap)
            {
                for (int tries = 0; tries < main::kOsdPresetCount; tries++)
                {
                    next = (next + 1) % main::kOsdPresetCount;
                    if (quickPresetSelectable(next)) break;
                }
            }
            else if (delta < 0)
            {
                int cand = (cur == main::kOsdPresetCustom) ? quickPresetMax() : (cur - 1);
                while (cand >= main::kOsdPresetOff && !quickPresetSelectable(cand)) cand--;
                if (cand >= main::kOsdPresetOff) next = cand;
            }
            else if (delta > 0)
            {
                int cand = cur + 1;
                while (cand <= main::kOsdPresetCustom3 && !quickPresetSelectable(cand)) cand++;
                if (cand <= main::kOsdPresetCustom3) next = cand;
            }
        }
        else if (r.kind == kKindToggle)
        {
            next = wrap ? (cur ? 0 : 1) : (delta > 0 ? 1 : (delta < 0 ? 0 : cur));
        }
        else if (wrap)
        {
            next = cur >= r.maxVal ? r.minVal : cur + 1;
        }
        else
        {
            next = cur + delta;
            if (next < r.minVal) next = r.minVal;
            if (next > r.maxVal) next = r.maxVal;
        }
        if (next == cur)
        {
            if (!wrap && delta != 0)
            {
                triggerQuickWallTap(delta > 0 ? 1 : -1);
            }
            return;
        }
        s_wallTapTick = 0;
        s_wallFlashTick = 0;
        writeRowValue(r, static_cast<u8>(next));
        if (isQuickPresetRow(r))
        {
            applyPresetMask(static_cast<u8>(next));
            if (!s_newerOnCard && !s_olderLayoutOnCard)
            {
                s_statusNote = kNoteDefault;
            }
        }
        else if (r.kind == kKindToggle && !(r.source == kSrcOsd && r.offset == offsetof(OsdSettings, suggestedOsds)))
        {
            s_data.osd.preset = recomputeQuickPreset(s_data);
            if (next != 0)
            {
                Settings* live = liveSettings();
                if (live != NULL)
                {
                    u32 bit = 0u;
                    if (r.source == kSrcTechOsd)
                    {
                        bit = 1u << 19;
                    }
                    else if (r.source == kSrcExtraOsd)
                    {
                        bit = r.offset == 0 ? (1u << 20) : (1u << 21);
                    }
                    else if (r.source == kSrcOsd)
                    {
                        for (int i = 0; i < 19; i++)
                        {
                            if (kPresetOffsets[i] == r.offset) { bit = 1u << i; break; }
                        }
                    }
                    if (bit != 0u)
                    {
                        for (int i = 0; i < main::kDrillOsdSlotCount; i++)
                        {
                            live->drillOsds.slots[i].mutedMask &= ~bit;
                        }
                    }
                }
            }
            if (!s_newerOnCard && !s_olderLayoutOnCard)
            {
                s_statusNote = kNoteDefault;
            }
        }
        pushLive();
        s_dirty = true;
        s_anim.hasCursor = 0;
        sound(game::kSoundMove);
    }
#pragma dont_inline reset

#pragma dont_inline on
    static bool resetSettingsFromQuickSetup()
    {
        if (storage::writable() != storage::kOk)
        {
            TM_LOG("osdquick: settings reset refused: card not writable\n");
            return false;
        }
        defaultQuickSetupData(s_data);
        memset(&s_osdPresets, 0, sizeof(s_osdPresets));
        s_hasCard = false;
        s_cardSize = 0;
        s_dirty = true;
        if (!flushChanges())
        {
            return false;
        }
        u8* block = services().settings();
        if (block != NULL)
        {
            // Force match's settings loader to re-initialize all 19 areas from
            // shipped defaults + the clean default file queued above.
            Settings* live = reinterpret_cast<Settings*>(block + block::kSettings);
            live->magic = 0u;
            storage::State* st = storage::blockState(block);
            if (st != NULL)
            {
                st->magic = 0u;
            }
        }
        return true;
    }

    static void handleResetAction(u8 idx)
    {
        if (s_resetArmed != static_cast<u8>(idx + 1u))
        {
            s_resetArmed = static_cast<u8>(idx + 1u);
            s_statusNote = kNoteConfirmReset;
            sound(game::kSoundMove);
            return;
        }
        s_resetArmed = 0;
        if ((idx == 0u || idx == 2u) && (s_newerOnCard || s_olderLayoutOnCard))
        {
            s_statusNote = s_newerOnCard ? kNoteNewer : kNoteOlder;
            sound(game::kSoundError);
            return;
        }
        bool ok = true;
        if (idx != 1u && !s_newerOnCard && !s_olderLayoutOnCard)
        {
            ok = resetSettingsFromQuickSetup() && ok;
        }
        if (idx != 0u)
        {
            bool bestsOk = bests::resetAndSave(session());
            select::refreshPill();
            ok = bestsOk && ok;
        }
        if (!ok)
        {
            s_statusNote = kNoteSaveFailed;
            TM_LOG("osdquick: reset action %u failed\n", static_cast<unsigned>(idx));
            sound(game::kSoundError);
            return;
        }
        s_statusNote = static_cast<u8>(kNoteResetSettings + (idx < 3u ? idx : 2u));
        TM_LOG("osdquick: reset action %u\n", static_cast<unsigned>(idx));
        sound(game::kSoundConfirm);
    }
#pragma dont_inline reset

    void attach()
    {
        s_open = false;
        s_view = kViewMain;
        s_resetArmed = 0;
        s_dirty = false;
        s_driver.resetOnAttach();
        s_cursor[0] = s_cursor[1] = s_cursor[2] = 0;
        s_scroll[0] = s_scroll[1] = s_scroll[2] = 0;
        memset(s_rep, 0, sizeof(s_rep));
        s_statusNote = kNoteDefault;
        ui::style::modalAnimReset(s_anim);
        s_slideTick = s_slideMax = 0;
        s_slideDir = 0;
        s_wallTapTick = s_wallFlashTick = 0;
        s_wallDir = 0;
        loadFromCardAndLive();
    }

    void detach()
    {
        finishPendingWrite();
        if (!s_driver.active())
        {
            s_driver.poll();
        }
        flushChanges();
        finishPendingWrite();
        storage::freeWriteBuffer(s_cardBuf, storage::kOk);
        s_open = false;
        s_view = kViewMain;
        s_resetArmed = 0;
    }

    bool osdSummaryText(char* buf, u32 cap)
    {
        if (buf == NULL || cap == 0u)
        {
            return false;
        }
        int active = activeIndividualOsdCount();
        if (active == 0)
        {
            snprintf(buf, cap, "%s", presetLabel(main::kOsdPresetOff));
            return false;
        }
        u8 p = s_data.osd.preset;
        if (p >= main::kOsdPresetEssentials && p < main::kOsdPresetCustom)
        {
            snprintf(buf, cap, "%s", presetLabel(p));
            return true;
        }
        snprintf(buf, cap, "%d Active", active);
        return true;
    }

    void open(int port, u32 controllerType)
    {
        loadFromCardAndLive();
        s_open = true;
        s_view = kViewMain;
        s_resetArmed = 0;
        s_dirty = false;
        s_type = controllerType;
        s_cursor[0] = s_cursor[1] = s_cursor[2] = 0;
        s_scroll[0] = s_scroll[1] = s_scroll[2] = 0;
        memset(s_rep, 0, sizeof(s_rep));
        ui::style::modalAnimOpen(s_anim);
        s_slideTick = s_slideMax = 0;
        s_slideDir = 0;
        s_wallTapTick = s_wallFlashTick = 0;
        s_wallDir = 0;
        TM_LOG("osdquick: opened for port %d\n", port + 1);
    }

    bool isOpen()
    {
        return s_open;
    }

    void setControllerType(u32 controllerType)
    {
        if (s_type != controllerType)
        {
            s_type = controllerType;
            }
    }

    void step(int, const Input& in)
    {
        if (!s_open) return;
        s_type = in.type;
        const game::PadMap& map = menuPadMap(in.type);
        int view = static_cast<int>(s_view);
        int count = 0;
        const QuickRow* rows = activeRows(count);

        bool up = (in.held & map.up) || in.stickY > kStickDeadZone;
        bool down = (in.held & map.down) || in.stickY < -kStickDeadZone;
        bool left = (in.held & game::kPadDLeft) || in.stickX < -kStickDeadZone;
        bool right = (in.held & game::kPadDRight) || in.stickX > kStickDeadZone;
        if (stepRepeat(s_rep[0], up && !down) && s_cursor[view] > 0)
        {
            s_cursor[view]--;
            s_resetArmed = 0;
            if (s_statusNote == kNoteConfirmReset && !s_newerOnCard && !s_olderLayoutOnCard)
            {
                s_statusNote = kNoteDefault;
            }
            keepVisible(view);
            sound(game::kSoundMove);
        }
        if (stepRepeat(s_rep[1], down && !up) && s_cursor[view] + 1 < count)
        {
            s_cursor[view]++;
            s_resetArmed = 0;
            if (s_statusNote == kNoteConfirmReset && !s_newerOnCard && !s_olderLayoutOnCard)
            {
                s_statusNote = kNoteDefault;
            }
            keepVisible(view);
            sound(game::kSoundMove);
        }
        const QuickRow& curRow = rows[s_cursor[view]];
        if (stepRepeat(s_rep[2], left && !right))
        {
            adjustRow(curRow, -1);
        }
        if (stepRepeat(s_rep[3], right && !left))
        {
            adjustRow(curRow, 1);
        }
        if ((in.pressed & map.confirm) != 0)
        {
            if (curRow.kind == kKindSub)
            {
                s_view = curRow.offset;
                s_resetArmed = 0;
                s_cursor[s_view] = 0;
                s_scroll[s_view] = 0;
                s_anim.hasCursor = 0;
                s_anim.hasScroll = 0;
                startSlide(7, 1);
                        sound(game::kSoundConfirm);
                return;
            }
            if (curRow.kind == kKindAction)
            {
                handleResetAction(curRow.offset);
                return;
            }
            adjustRow(curRow, 1, true);
            return;
        }
        if ((in.pressed & map.back) != 0)
        {
            if (s_resetArmed != 0)
            {
                s_resetArmed = 0;
                if (!s_newerOnCard && !s_olderLayoutOnCard)
                {
                    s_statusNote = kNoteDefault;
                }
                sound(game::kSoundMove);
                return;
            }
            if (s_view != kViewMain)
            {
                s_view = kViewMain;
                s_anim.hasCursor = 0;
                s_anim.hasScroll = 0;
                startSlide(5, -1);
                sound(game::kSoundMove);
                return;
            }
            flushChanges();
            s_open = false;
            sound(game::kSoundBack);
            TM_LOG("osdquick: closed\n");
        }
    }

    void update()
    {
        int ev = s_driver.poll(s_cardBuf);
        if (ev == storage::DualSlotFile::kPollStaleDrained)
        {
            if (s_needCardReload)
            {
                s_needCardReload = false;
                loadFromCardAndLive(s_dirty);
            }
            if (s_dirty) flushChanges();
            return;
        }
        if (ev == storage::DualSlotFile::kPollWriteDone)
        {
            completeWrite(true);
            if (s_dirty) flushChanges();
        }
    }

    static const float kOqRowH = 25.0f;
    static const float kOqRowPitch = 30.0f;
    static const float kOqInL43 = 59.0f;
    static const float kOqInR43 = 581.0f;
    static const float kOqSbX43 = 565.0f;
    static const float kOqHlL43 = 67.0f;
    static const float kOqHlR43 = 560.0f;
    static const float kOqPillL43 = 384.0f;
    static const float kOqRowBaseTop = 93.0f; // 71 (hdrBot) + 2 (kFibHair) + 20

    struct QuickRowsCtx {
        const QuickRow* rows;
        int cursor;
        float rowTop;
        float sxOff;
        float paneAlpha;
    };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void drawQuickRowsLayer(int drawStart, int drawEnd, float scrollY, const float*, int passMode,
                                   float lensTop, float lensBot, void* rawCtx)
    {
        using namespace ui::style;
        const QuickRowsCtx& c = *static_cast<const QuickRowsCtx*>(rawCtx);
        float pillL43 = kOqPillL43 + c.sxOff;
        float pillR43 = kOqHlR43 + c.sxOff;
        float nameX = cx(kOqHlL43 + c.sxOff + 26.0f);
        float nameMaxW = w(257.0f);
        float pillCenter = (cx(pillL43) + cx(pillR43)) * 0.5f;
        float valMaxW = w(132.0f);
        float rowScale = scaleForCap(kLabRowCap);
        float capOff = (kOqRowH - kLabRowCap) * 0.5f;
        float subArrowR = cx(pillR43 - 10.0f);
        float subTxtR = cx(pillR43 - 25.0f);
        float subMaxW = valMaxW - gw(20.0f);
        for (int sub = 0; sub < 2; sub++)
        {
            for (int idx = drawStart; idx < drawEnd; idx++)
            {
                float y = c.rowTop + static_cast<float>(idx) * kOqRowPitch - scrollY;
                if (passMode == 2 && (y + kOqRowH <= lensTop || y >= lensBot))
                {
                    continue;
                }
                const QuickRow& row = c.rows[idx];
                bool sel = passMode == 2 ? true : (passMode == 0 && idx == c.cursor);
                bool on = rowEnabled(row);
                u8 v = readRowValue(row);
                bool isHi = quickRowHighlighted(row, v);

                if (sub == 0)
                {
                    if (row.kind == kKindSub)
                    {
                        float midY = y + kOqRowH * 0.5f;
                        gfx::fillTri(subArrowR - gw(5.0f), midY, subArrowR - gw(11.0f), midY - 4.0f,
                                     subArrowR - gw(11.0f), midY + 4.0f,
                                     scaleAlpha(sel ? kLabGoldInk : kLabMutedText, c.paneAlpha));
                    }
                    else if (row.kind == kKindAction)
                    {
                        if (s_resetArmed == static_cast<u8>(row.offset + 1u))
                        {
                            drawValuePill(pillL43, pillR43, y, kOqRowH, false, true, sel);
                        }
                    }
                    else
                    {
                        drawValuePill(pillL43, pillR43, y, kOqRowH, isHi, on, sel);
                        if (sel && on)
                        {
                            bool atMin = isQuickPresetRow(row) ? (v <= main::kOsdPresetOff)
                                                               : (v <= row.minVal);
                            bool atMax = isQuickPresetRow(row) ? (v >= quickPresetMax())
                                                               : (v >= row.maxVal);
                            gfx::Rgba arrCol = isHi ? kLabFocusGold : kLabGoldInk;
                            gfx::Rgba leftCol = atMin ? scaleAlpha(arrCol, 0.25f) : arrCol;
                            gfx::Rgba rightCol = atMax ? scaleAlpha(arrCol, 0.25f) : arrCol;
                            float leftShift = 0.0f;
                            float rightShift = 0.0f;
                            float tapOff = s_wallTapTick > 0
                                               ? static_cast<float>(s_wallDir) * (static_cast<float>(s_wallTapTick) * 0.4f)
                                               : 0.0f;
                            if (s_wallFlashTick > 0)
                            {
                                if (s_wallDir < 0 && atMin)
                                {
                                    leftCol = 0xF0A830FFu;
                                    leftShift = tapOff;
                                }
                                else if (s_wallDir > 0 && atMax)
                                {
                                    rightCol = 0xF0A830FFu;
                                    rightShift = tapOff;
                                }
                            }
                            drawValueArrowsEx(pillL43, pillR43, y, kOqRowH, scaleAlpha(leftCol, c.paneAlpha),
                                              scaleAlpha(rightCol, c.paneAlpha), leftShift, rightShift);
                        }
                    }
                    continue;
                }

                float ty = textYForCap(y + capOff, rowScale);
                gfx::Rgba nameCol = scaleAlpha(sel ? (on ? kLabGoldInk : kLabGoldInkMuted) : (on ? kText : kTextDisabled),
                                               c.paneAlpha);
                drawFitText(nameX, ty, rowName(static_cast<int>(s_view), idx), nameCol, rowScale, nameMaxW);

                char buf[24];
                const char* valTxt = buf;
                if (row.kind == kKindSub)
                {
                    if (row.offset == kViewAllOsds)
                    {
                        int cnt = activeIndividualOsdCount();
                        snprintf(buf, sizeof(buf), cnt > 0 ? "%d Active" : "All Off", cnt);
                        float tw = gfx::textWidth(buf, rowScale);
                        if (tw > subMaxW) tw = subMaxW;
                        drawFitText(subTxtR - tw, ty, buf,
                                    scaleAlpha(sel ? kLabGoldInk : kLabMutedText, c.paneAlpha), rowScale, subMaxW);
                    }
                    continue;
                }
                if (row.kind == kKindAction)
                {
                    if (s_resetArmed == static_cast<u8>(row.offset + 1u))
                    {
                        const char* confirmTxt = s_type == gfPadType::WIIMOTE ? "2: Confirm" : "A: Confirm";
                        drawFitText(pillCenter, ty, confirmTxt,
                                    scaleAlpha(sel ? kLabConfirmInkOnGold : kLabFocusGold, c.paneAlpha), rowScale,
                                    valMaxW, true);
                    }
                    continue;
                }
                if (row.kind == kKindToggle)
                {
                    valTxt = v != 0 ? "On" : "Off";
                }
                else if (row.kind == kKindInt)
                {
                    snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(v));
                }
                else
                {
                    valTxt = choiceLabel(row, v);
                }
                gfx::Rgba valCol = scaleAlpha(on ? ((sel && !isHi) ? kLabGoldInk : kLabWhiteText) : kTextDisabled,
                                              c.paneAlpha);
                drawFitText(pillCenter, ty, valTxt, valCol, rowScale, valMaxW, true);
            }
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void draw()
    {
        using namespace ui::style;
        float rowScale = scaleForCap(kLabRowCap);
        if (gfx::lineHeight(rowScale) <= 0.0f) return;

        float alpha = 1.0f;
        float dy = modalAnimStep(s_anim, alpha);

        static const ModalFrame kFrame = {
            56.0f, 584.0f, 34.0f, 446.0f, 71.0f, 379.0f, 407.0f, 326.0f, kLabModalBackdrop
        };
        static const SlideListGeom kListGeom = {
            kVisibleRows, kOqHlL43, kOqHlR43, kOqRowBaseTop, kOqRowH, kOqRowPitch, 8.5f,
            kOqInL43, 73.0f, kOqSbX43 - 2.0f, 379.0f, kOqSbX43
        };
        const float inTop = kFrame.topY + dy + kLabBorder;
        const float inBot = kFrame.botY + dy - kLabBorder;
        const float descTop = kFrame.descTop + dy;
        const float footTop = kFrame.footTop + dy;
        const char* title = s_view == kViewAllOsds ? "All OSDs"
                          : (s_view == kViewResetData ? "Reset Data" : "Quick Setup");
        drawModalFrame(kFrame, title, dy, alpha);

        float hdrMid = (inTop + kFrame.hdrBot + dy) * 0.5f;
        const char* sub = statusNoteText(s_statusNote);
        float subScale = scaleForCap(kTypeMeta);
        float subW = gfx::textWidth(sub, subScale);
        float subMax = w(kOqInR43 - kFrame.ribbonRight43 - kFibPad);
        float subDrawW = subW > subMax ? subMax : subW;
        drawFitText(cx(kOqInR43 - kFibPad) - subDrawW, textYForCap(hdrMid - kTypeMeta * 0.5f, subScale), sub,
                    s_statusNote != kNoteDefault ? kLabFocusGold : kLabMutedText, subScale, subMax);

        int view = static_cast<int>(s_view);
        int rowCount = 0;
        const QuickRow* rows = activeRows(rowCount);
        int cursor = s_cursor[view];

        float sxOff = 0.0f;
        float paneAlpha = 1.0f;
        stepPaneSlide(s_slideTick, s_slideMax, s_slideDir, sxOff, paneAlpha);

        float stripeR = 0.0f;
        if (cursor >= 0 && cursor < rowCount)
        {
            const QuickRow& selRow = rows[cursor];
            stripeR = (selRow.kind == kKindSub
                       || (selRow.kind == kKindAction && s_resetArmed != static_cast<u8>(selRow.offset + 1u)))
                          ? (kOqHlR43 + sxOff - 18.0f)
                          : (kOqPillL43 + sxOff + 4.5f);
        }

        QuickRowsCtx rowsCtx = {rows, cursor, kOqRowBaseTop + dy, sxOff, paneAlpha};
        SlideListDyn listDyn = {
            rowCount, cursor, s_scroll[view], dy, sxOff, stripeR, paneAlpha, 0.0f, 0, &s_anim
        };
        drawSlidingList(kListGeom, listDyn, drawQuickRowsLayer, &rowsCtx);
        if (s_wallTapTick > 0) s_wallTapTick--;
        if (s_wallFlashTick > 0) s_wallFlashTick--;

        const char* help = helpText(view, cursor);
        float hScale = scaleForCap(kTypeMeta);
        float hy = textYForCap(descTop + kFibHair + (footTop - descTop - kFibHair - kTypeMeta) * 0.5f, hScale);
        drawFitText(cx(kOqInL43 + kFibPad), hy, help, kLabDescText, hScale, w(kOqInR43 - kOqInL43 - 2.0f * kFibPad));

        BtnGlyphs g = btnGlyphs(s_type);
        float fy = footTop + kFibHair + (inBot - (footTop + kFibHair)) * 0.5f;
        float fx = cx(kOqInL43 + kFibPad);
        u8 flags = kBadgeRound | kBadgeTightGap;
        const char* okLabel = rows[cursor].kind == kKindSub
                                  ? "Open"
                                  : (rows[cursor].kind == kKindAction ? (s_resetArmed != 0 ? "Confirm" : "Select")
                                                                      : "Toggle / Cycle");
        const char* backLabel = s_view != kViewMain ? "Back"
                              : ((s_newerOnCard || s_olderLayoutOnCard) ? "Back" : "Back & Save");
        FooterBadgeItem foot[2] = {
            {g.ok, okLabel, kBtnA, flags, kLabMutedText},
            {g.back, backLabel, kBtnB, flags, kLabMutedText}
        };
        drawFooterBadges(fx, fy, 16.0f, foot, 2);
    }
}
}
}
