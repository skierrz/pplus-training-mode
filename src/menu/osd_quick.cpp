#include "menu/osd_quick.h"

#include <cstdio>
#include <gf/gf_pad_status.h>
#include <stddef.h>
#include <string.h>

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
#include "menu/services.h"
#include "menu/session.h"
#include "menu/sound.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_map.h"
#include "shared/log.h"
#include "shared/per_char_bests.h"

namespace tm {
namespace menu {
namespace osdQuick {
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
        kOsdPresetsUsed = offsetof(OsdPresetsSettings, reserved),
        kCpuTechOsdOff = offsetof(main::CpuSettings, options.techTrackerOsd),
        kAreaGen = 1,
        kWaitMs = 3000,
        kStickDeadZone = 40,
        kVisibleRows = 9,
        kRepeatStart = ui::style::kRepeatStart,
        kRepeatEvery = ui::style::kRepeatEvery
    };
    TM_STATIC_ASSERT(kGeneralUsed == 16, tm_osd_quick_general_used_bytes);
    TM_STATIC_ASSERT(kDisplayUsed == sizeof(main::DisplaySettings), tm_osd_quick_display_used_bytes);
    TM_STATIC_ASSERT(kOsdUsed == 32, tm_osd_quick_used_bytes);
    TM_STATIC_ASSERT(kOsdPresetsUsed == 12, tm_osd_quick_presets_used_bytes);

    static const char* const kNames[2] = {"settings-a.bin", "settings-b.bin"};
    static const char* const kPresets[] = {
        "Custom", "Essentials", "Movement", "Defense", "All Off", "Custom 1", "Custom 2", "Custom 3"
    };
    static const char* const kPositions[] = {"HUD", "Sides", "Top Left", "Top Right"};
    static const char* const kWho[] = {"Off", "P1", "CPU", "Both"};
    static const char* const kFrameMeter[] = {"Off", "P1 Top", "CPU Top"};
    static const char* const kTiming[] = {"Off", "All", "L-Cancel", "Wavedash", "Actionable"};
    static const char* const kSparkle[] = {"Off", "Perfect Wavedash", "Short Hop", "Both"};
    TM_STATIC_ASSERT(sizeof(kPresets) / sizeof(kPresets[0]) == main::kOsdPresetCount, tm_osd_quick_presets_len);
    TM_STATIC_ASSERT(sizeof(kPositions) / sizeof(kPositions[0]) == osd::kPositionCount, tm_osd_quick_pos_len);
    TM_STATIC_ASSERT(sizeof(kFrameMeter) / sizeof(kFrameMeter[0]) == main::kActionLogTargetCount,
                     tm_osd_quick_frame_meter_len);
    TM_STATIC_ASSERT(sizeof(kTiming) / sizeof(kTiming[0]) == main::kTimingMeterCount, tm_osd_quick_timing_len);
    TM_STATIC_ASSERT(sizeof(kSparkle) / sizeof(kSparkle[0]) == main::kTechSparkleCount, tm_osd_quick_sparkle_len);

    enum RowKind { kKindChoice = 0, kKindInt = 1, kKindToggle = 2, kKindSub = 3, kKindAction = 4 };
    enum DataSrc { kSrcOsd = 0, kSrcDisplay = 1, kSrcGeneral = 2, kSrcTechOsd = 3, kSrcNone = 4 };
    enum QuickView { kViewMain = 0, kViewAllOsds = 1, kViewResetData = 2, kViewCount = 3 };

    struct QuickRow {
        const char* name;
        u8 kind;
        u8 source;
        u8 offset;
        u8 minVal;
        u8 maxVal;
        const char* const* labels;
    };

#define TM_QOFF(f) static_cast<u8>(offsetof(OsdSettings, f))
#define TM_DOFF(f) static_cast<u8>(offsetof(DisplaySettings, f))
#define TM_GOFF(f) static_cast<u8>(offsetof(GeneralSettings, f))

    // Quick Setup main view (9 daily controls + Reset Data tucked at the very bottom).
    static const QuickRow kMainRows[] = {
        {"OSD Preset",          kKindChoice, kSrcOsd,     TM_QOFF(preset),        0, main::kOsdPresetCount - 1,      kPresets},
        {"OSD Position",        kKindChoice, kSrcOsd,     TM_QOFF(position),      0, osd::kPositionCount - 1,        kPositions},
        {"Input Viewer",        kKindChoice, kSrcDisplay, TM_DOFF(inputViewer),   0, 3,                              kWho},
        {"Frame Meter",         kKindChoice, kSrcGeneral, TM_GOFF(actionLog),     0, main::kActionLogTargetCount - 1, kFrameMeter},
        {"Hitboxes",            kKindChoice, kSrcDisplay, TM_DOFF(hitboxes),      0, 3,                              kWho},
        {"Overhead Timing Bar", kKindChoice, kSrcOsd,     TM_QOFF(timingMeter),   0, main::kTimingMeterCount - 1,    kTiming},
        {"Tech Sparkle",        kKindChoice, kSrcOsd,     TM_QOFF(techSparkle),   0, main::kTechSparkleCount - 1,    kSparkle},
        {"Suggested OSDs",      kKindToggle, kSrcOsd,     TM_QOFF(suggestedOsds), 0, 1,                              NULL},
        {"All OSDs",            kKindSub,    kSrcNone,    kViewAllOsds,           0, 0,                              NULL},
        {"Reset Data",          kKindSub,    kSrcNone,    kViewResetData,         0, 0,                              NULL}
    };

    static const QuickRow kSubRows[] = {
        {"P+ Tech OSD",         kKindToggle, kSrcTechOsd, 0,                              0, 1,              NULL},
        {"Wavedash",            kKindToggle, kSrcOsd,     TM_QOFF(wavedash),              0, 1,              NULL},
        {"L-Cancel",            kKindToggle, kSrcOsd,     TM_QOFF(lCancel),               0, 1,              NULL},
        {"Ledgedash Info",      kKindToggle, kSrcOsd,     TM_QOFF(ledgedashInfo),         0, 1,              NULL},
        {"Act OoS",             kKindToggle, kSrcOsd,     TM_QOFF(actOos),                0, 1,              NULL},
        {"Shield Advantage",    kKindToggle, kSrcOsd,     TM_QOFF(frameAdvantage),        0, 1,              NULL},
        {"Hit Advantage",       kKindToggle, kSrcOsd,     TM_QOFF(frameAdvantageOnHit),   0, 1,              NULL},
        {"Advantage Tolerance", kKindInt,    kSrcOsd,     TM_QOFF(advantageTolerance),    0, 5,              NULL},
        {"Dashback",            kKindToggle, kSrcOsd,     TM_QOFF(dashback),              0, 1,              NULL},
        {"Powershield",         kKindToggle, kSrcOsd,     TM_QOFF(powershield),           0, 1,              NULL},
        {"Act OoLag",           kKindToggle, kSrcOsd,     TM_QOFF(actOoLag),              0, 1,              NULL},
        {"Act OoAirborne",      kKindToggle, kSrcOsd,     TM_QOFF(actOoAirborne),         0, 1,              NULL},
        {"Act OoHitstun",       kKindToggle, kSrcOsd,     TM_QOFF(actOoHitstun),          0, 1,              NULL},
        {"Jump Cancel",         kKindToggle, kSrcOsd,     TM_QOFF(jumpCancel),            0, 1,              NULL},
        {"Fastfall Timing",     kKindToggle, kSrcOsd,     TM_QOFF(fastfall),              0, 1,              NULL},
        {"Boost Grab / DACUS",  kKindToggle, kSrcOsd,     TM_QOFF(boostGrab),             0, 1,              NULL},
        {"SDI Inputs",          kKindToggle, kSrcOsd,     TM_QOFF(sdi),                   0, 1,              NULL},
        {"Tech Lockout",        kKindToggle, kSrcOsd,     TM_QOFF(lockoutTimers),         0, 1,              NULL},
        {"Combo Counter",       kKindToggle, kSrcOsd,     TM_QOFF(comboCounter),          0, 1,              NULL},
        {"Mash Out",            kKindToggle, kSrcOsd,     TM_QOFF(grabBreakout),          0, 1,              NULL},
        {"Item Throw",          kKindToggle, kSrcOsd,     TM_QOFF(itemThrow),             0, 1,              NULL},
        {"Max OSDs",            kKindInt,    kSrcOsd,     TM_QOFF(maxMessages),           1, osd::kPerPlayer, NULL}
    };

    static const char* const kMainHelp[] = {
        "Apply Essentials, Movement, Defense, or Custom 1-3.",
        "Where OSD notifications appear during matches.",
        "Live GameCube stick and button overlays.",
        "Live startup, active, and lag frame strip.",
        "Draw attack, grab, shield, and hurtbox bubbles.",
        "Floating timing bar above fighters.",
        "Visual flash on Frame-1 Wavedash or Short Hop.",
        "Auto-show relevant OSDs in drills without changing Lab OSDs.",
        "Open all 20 individual OSDs, Max OSDs, and Tolerance.",
        "Reset Lab settings, Personal Bests, or all P+TMM data safely."
    };

    static const QuickRow kResetRows[] = {
        {"Reset Settings",       kKindAction, kSrcNone, 0, 0, 0, NULL},
        {"Reset Personal Bests", kKindAction, kSrcNone, 1, 0, 0, NULL},
        {"Reset All P+TMM Data", kKindAction, kSrcNone, 2, 0, 0, NULL}
    };

    static const char* const kResetHelp[] = {
        "Reset all Lab settings to defaults (keeps PBs & recordings).",
        "Clear all per-character Personal Bests (keeps settings & recordings).",
        "Reset settings and Personal Bests (exported recordings stay safe)."
    };
#undef TM_QOFF
#undef TM_DOFF
#undef TM_GOFF

    enum {
        kMainCount = static_cast<int>(sizeof(kMainRows) / sizeof(kMainRows[0])),
        kSubCount = static_cast<int>(sizeof(kSubRows) / sizeof(kSubRows[0])),
        kResetCount = static_cast<int>(sizeof(kResetRows) / sizeof(kResetRows[0]))
    };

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
        0x0003Fu, // Essentials
        0x83B47u, // Movement (includes P+ Tech OSD bit 19)
        0x2C498u, // Defense
        0x00000u  // All Off
    };

    void defaultOsdSettings(OsdSettings& out)
    {
        memset(&out, 0, sizeof(out));
        out.position = osd::kPositionSides;
        out.advantageTolerance = 1;
        out.maxMessages = 4;
        out.bgColor = main::kOsdBgTeal;
        out.bgAlpha = main::kDefaultOsdAlpha;
        out.menuAccent = main::kMenuAccentTeal;
        out.infoBgColor = main::kInfoBgDefault;
        out.infoBgAlpha = main::kInfoAlphaDefault;
        out.timingMeter = main::kTimingMeterOff;
        out.preset = main::kOsdPresetAllOff;
        out.techSparkle = main::kTechSparkleOff;
        out.colorblindMode = main::kColorblindOff;
        out.suggestedOsds = 1;
    }

    void defaultCpuSettings(main::CpuSettings& out)
    {
        memset(&out, 0, sizeof(out));
        out.options.control = cpu::kControlLab;
        out.options.counterGround = 1;
        out.options.counterAir = 4;
        out.options.counterShield = 1;
        out.options.infiniteShields = cpu::kShieldsUntilHit;
        out.options.shieldHealth = cpu::kShieldFull;
        for (int i = 0; i < 4; i++)
        {
            out.options.techChance[i] = 25;
            out.options.getupChance[i] = 25;
            out.options.revSlot2Weight[i] = 50;
        }
        out.options.advHit = 1;
        out.options.advGround = 1;
        out.options.advAir = 4;
        out.options.advShield = 1;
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
        out.display.hud = 1;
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
                u32 room = (static_cast<u32>(ps.used) + 3u) & ~3u;
                if (at + room > outCap) return false;
                outEntries[n].id = ps.id;
                outEntries[n].generation = ps.generation;
                outEntries[n].used = ps.used;
                outEntries[n].offset = at;
                memcpy(outFile + at, ps.data, ps.used);
                at += room;
                n++;
            }
            else
            {
                u32 room = (static_cast<u32>(src.used) + 3u) & ~3u;
                if (at + room > outCap) return false;
                outEntries[n].id = src.id;
                outEntries[n].generation = src.generation;
                outEntries[n].used = src.used;
                outEntries[n].offset = at;
                if (src.used > 0)
                {
                    memcpy(outFile + at, inFile + src.offset, src.used);
                }
                if (techTrackerOsd >= 0 && src.id == storage::kAreaCpu && src.generation == 1
                    && src.used > kCpuTechOsdOff)
                {
                    outFile[at + kCpuTechOsdOff] = static_cast<u8>(techTrackerOsd ? 1u : 0u);
                }
                at += room;
                n++;
            }
        }
        for (int p = 0; p < patchCount; p++)
        {
            if (seen[p]) continue;
            const AreaPatchSpec& ps = patches[p];
            u32 room = (static_cast<u32>(ps.used) + 3u) & ~3u;
            if (at + room > outCap) return false;
            outEntries[n].id = ps.id;
            outEntries[n].generation = ps.generation;
            outEntries[n].used = ps.used;
            outEntries[n].offset = at;
            memcpy(outFile + at, ps.data, ps.used);
            at += room;
            n++;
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
        u32 tableOff = sizeof(FileHeader) + sizeof(SettingsHead);
        if (inFile != NULL && inSize >= tableOff)
        {
            const SettingsHead* ihead = reinterpret_cast<const SettingsHead*>(inFile + sizeof(FileHeader));
            if (validAreaTable(inFile, inSize, tableOff, ihead->areaCount))
            {
                const AreaEntry* inEntries = reinterpret_cast<const AreaEntry*>(inFile + tableOff);
                for (u16 i = 0; i < ihead->areaCount; i++)
                {
                    if (inEntries[i].id == storage::kAreaCpu)
                    {
                        hasCpuArea = true;
                        break;
                    }
                }
            }
        }
        main::CpuSettings cpuDef;
        AreaPatchSpec patches[4] = {
            {storage::kAreaGeneral, kAreaGen, kGeneralUsed, &data.general},
            {storage::kAreaDisplay, kAreaGen, kDisplayUsed, &data.display},
            {storage::kAreaOsd, kAreaGen, kOsdUsed, &data.osd},
            {storage::kAreaCpu, kAreaGen, static_cast<u16>(sizeof(main::CpuSettings)), &cpuDef}
        };
        int patchCount = 3;
        if (!hasCpuArea && data.techTrackerOsd != 0)
        {
            defaultCpuSettings(cpuDef);
            cpuDef.options.techTrackerOsd = 1;
            patchCount = 4;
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

    enum Phase { kIdle, kFolder, kWrite };
    struct Repeat {
        u16 held;
        u16 next;
    };

    static storage::Job s_job;
    static u8* s_cardBuf = NULL;
    static u8* s_writeBuf = NULL;
    static u32 s_cardSize = 0;
    static u32 s_cardSeq = 0;
    static u8 s_cardSlot = 1;
    static bool s_hasCard = false;
    static bool s_newerOnCard = false;
    static bool s_olderLayoutOnCard = false;

    static int s_phase = kIdle;
    static bool s_jobStale = false;
    static u8 s_pendingSlot = 0;
    static u32 s_pendingSeq = 0;
    static u32 s_pendingSize = 0;

    static bool s_open = false;
    static u8 s_view = kViewMain;
    static u8 s_resetArmed = 0; // 0 = idle, 1..3 = Reset Data row 0..2 armed for confirm
    static bool s_dirty = false;
    static u32 s_type = gfPadType::GCC;
    static int s_cursor[kViewCount] = {0, 0, 0};
    static int s_scroll[kViewCount] = {0, 0, 0};
    static Repeat s_rep[4];
    static QuickSetupData s_data;
    static OsdPresetsSettings s_osdPresets;
    static const char* s_statusNote = NULL;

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
        if (preset == main::kOsdPresetCustom || preset >= main::kOsdPresetCount)
        {
            return;
        }
        u32 mask = 0u;
        if (preset >= main::kOsdPresetCustom1)
        {
            u32 slot = static_cast<u32>(preset - main::kOsdPresetCustom1);
            if (slot >= main::kOsdCustomSlotCount) return;
            u32 saved = s_osdPresets.customMask[slot];
            if ((saved & main::kOsdCustomSavedBit) == 0u)
            {
                return;
            }
            mask = saved & 0xFFFFFu;
        }
        else
        {
            mask = kPresetMasks[preset - 1];
        }
        u8* raw = reinterpret_cast<u8*>(&s_data.osd);
        for (int i = 0; i < 19; i++)
        {
            raw[kPresetOffsets[i]] = static_cast<u8>((mask >> i) & 1u);
        }
        s_data.techTrackerOsd = static_cast<s8>((mask >> 19) & 1u);
    }

    static int readCardSlot(int slot, u32& seq, u32& fileSize, u8* dst)
    {
        int status = 0;
        seq = 0;
        fileSize = 0;
        if (s_jobStale || s_job.busy()) return storage::kMissing;
        u8* buf = storage::allocReadBuffer(storage::kSettingsFileCap);
        if (buf == NULL) return storage::kNoMemory;
        if (!s_job.read(kNames[slot], buf, sizeof(FileHeader)))
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kMissing;
        }
        int r = s_job.wait(kWaitMs, status);
        if (r != storage::kOk)
        {
            if (r == storage::kBusy) s_jobStale = true;
            storage::freeReadBuffer(buf, r, status);
            return r == storage::kBusy ? storage::kMissing : r;
        }
        const FileHeader* h = reinterpret_cast<const FileHeader*>(buf);
        r = storage::checkHeader(buf, sizeof(FileHeader), storage::kSettingsMagic, storage::kSettingsFormat, false);
        if (r != storage::kOk && r != storage::kNewer)
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return r;
        }
        u32 minSz = r == storage::kNewer ? sizeof(FileHeader) : (sizeof(FileHeader) + sizeof(SettingsHead));
        u32 sz = h->size;
        if (sz < minSz)
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kCorrupt;
        }
        if (sz > storage::kSettingsFileCap)
        {
            if (r == storage::kNewer)
            {
                int onCard = storage::fileSize(kNames[slot]);
                if (onCard >= 0 && static_cast<u32>(onCard) >= sz)
                {
                    seq = h->sequence;
                    storage::freeReadBuffer(buf, storage::kOk, 0);
                    return storage::kNewer;
                }
            }
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kCorrupt;
        }
        if (!s_job.read(kNames[slot], buf, sz))
        {
            storage::freeReadBuffer(buf, storage::kOk, 0);
            return storage::kCorrupt;
        }
        r = s_job.wait(kWaitMs, status);
        if (r != storage::kOk)
        {
            if (r == storage::kBusy) s_jobStale = true;
            storage::freeReadBuffer(buf, r, status);
            return (r == storage::kMissing || r == storage::kBusy) ? storage::kCorrupt : r;
        }
        r = storage::checkHeader(buf, sz, storage::kSettingsMagic, storage::kSettingsFormat, true);
        if (r == storage::kNewer)
        {
            seq = reinterpret_cast<const FileHeader*>(buf)->sequence;
        }
        else if (r == storage::kOk)
        {
            const SettingsHead* head = reinterpret_cast<const SettingsHead*>(buf + sizeof(FileHeader));
            if (!validAreaTable(buf, sz, sizeof(FileHeader) + sizeof(SettingsHead), head->areaCount))
            {
                r = storage::kCorrupt;
            }
            else
            {
                seq = reinterpret_cast<const FileHeader*>(buf)->sequence;
                fileSize = sz;
                memcpy(dst, buf, sz);
            }
        }
        storage::freeReadBuffer(buf, storage::kOk, 0);
        return r;
    }

#pragma dont_inline on
    static void completeWrite(int result, int status, bool logFail)
    {
        if (result == storage::kOk && s_writeBuf != NULL)
        {
            s_cardSlot = s_pendingSlot;
            s_cardSeq = s_pendingSeq;
            s_cardSize = s_pendingSize;
            s_hasCard = (s_cardBuf != NULL);
            if (s_cardBuf != NULL)
            {
                memcpy(s_cardBuf, s_writeBuf, s_pendingSize);
            }
            storage::State* st = storage::blockState(services().settings());
            if (st != NULL && st->magic == storage::kStateMagic)
            {
                st->slot = s_cardSlot;
                st->sequence = s_cardSeq;
                // Resident baseline hash now lags the card; force next match save so
                // reverting back to the old match settings is never skipped.
                st->force = 1;
            }
            TM_LOG("osdquick: saved to %s (save %u, %u bytes)\n", kNames[s_cardSlot], s_cardSeq, s_cardSize);
        }
        else if (logFail)
        {
            TM_LOG("osdquick: save failed (status %d)\n", status);
        }
        storage::freeWriteBuffer(s_writeBuf, result);
        s_phase = kIdle;
    }
#pragma dont_inline reset

    static void finishPendingWrite()
    {
        if (s_phase == kIdle)
        {
            storage::freeWriteBuffer(s_writeBuf, storage::kOk);
            return;
        }
        int status = 0;
        int r = s_job.wait(kWaitMs, status);
        if (s_phase == kFolder && r != storage::kBusy && s_writeBuf != NULL)
        {
            s_phase = kWrite;
            r = s_job.write(kNames[s_pendingSlot], s_writeBuf, s_pendingSize) ? s_job.wait(kWaitMs, status)
                                                                              : storage::kBusy;
        }
        if (r == storage::kBusy) s_jobStale = true;
        completeWrite(r, status, false);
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

    static void loadFromCardAndLive()
    {
        finishPendingWrite();
        defaultQuickSetupData(s_data);
        memset(&s_osdPresets, 0, sizeof(s_osdPresets));
        s_hasCard = false;
        s_cardSize = 0;
        s_cardSeq = 0;
        s_cardSlot = 1;
        s_newerOnCard = false;
        s_olderLayoutOnCard = false;
        s_statusNote = NULL;
        if (s_cardBuf == NULL)
        {
            s_cardBuf = storage::allocWriteBuffer(storage::kSettingsFileCap);
        }

        u8 tmp[storage::kSettingsFileCap];
        int results[2];
        u32 seqs[2];
        u32 sizes[2];
        int best = -1;
        for (int slot = 0; slot < 2; slot++)
        {
            results[slot] = readCardSlot(slot, seqs[slot], sizes[slot], tmp);
            bool usable = results[slot] == storage::kOk || results[slot] == storage::kNewer;
            if (usable && (best < 0 || storage::sequenceNewer(seqs[slot], seqs[best])))
            {
                best = slot;
                if (results[slot] == storage::kOk && s_cardBuf != NULL)
                {
                    memcpy(s_cardBuf, tmp, sizes[slot]);
                    s_cardSize = sizes[slot];
                }
            }
        }
        bool onlyBDamaged = results[1] == storage::kCorrupt && results[0] != storage::kCorrupt;
        s_cardSlot = static_cast<u8>(best >= 0 ? best : (onlyBDamaged ? 0 : 1));
        s_cardSeq = best >= 0 ? seqs[best] : 0;

        if (best >= 0 && results[best] == storage::kNewer)
        {
            s_newerOnCard = true;
            s_statusNote = "Newer save on SD: read-only";
        }
        else if (best >= 0 && results[best] == storage::kOk && s_cardBuf != NULL)
        {
            const SettingsHead* head = reinterpret_cast<const SettingsHead*>(s_cardBuf + sizeof(FileHeader));
            if (head->layout > main::kSettingsVersion)
            {
                s_newerOnCard = true;
                s_statusNote = "Newer save on SD: read-only";
            }
            else if (head->layout < main::kSettingsVersion)
            {
                s_olderLayoutOnCard = true;
                s_statusNote = "Older save on SD: upgrade in match";
            }
            else
            {
                s_hasCard = true;
                u32 tableOff = sizeof(FileHeader) + sizeof(SettingsHead);
                const AreaEntry* entries = reinterpret_cast<const AreaEntry*>(s_cardBuf + tableOff);
                for (u16 i = 0; i < head->areaCount; i++)
                {
                    const AreaEntry& e = entries[i];
                    if (e.generation != kAreaGen) continue;
                    if (e.id == storage::kAreaGeneral)
                    {
                        u32 n = e.used < kGeneralUsed ? e.used : kGeneralUsed;
                        memcpy(&s_data.general, s_cardBuf + e.offset, n);
                    }
                    else if (e.id == storage::kAreaDisplay)
                    {
                        u32 n = e.used < kDisplayUsed ? e.used : kDisplayUsed;
                        memcpy(&s_data.display, s_cardBuf + e.offset, n);
                    }
                    else if (e.id == storage::kAreaOsd)
                    {
                        u32 n = e.used < kOsdUsed ? e.used : kOsdUsed;
                        memcpy(&s_data.osd, s_cardBuf + e.offset, n);
                    }
                    else if (e.id == storage::kAreaOsdPresets)
                    {
                        u32 n = e.used < kOsdPresetsUsed ? e.used : kOsdPresetsUsed;
                        memcpy(&s_osdPresets, s_cardBuf + e.offset, n);
                    }
                    else if (e.id == storage::kAreaCpu && e.used > kCpuTechOsdOff)
                    {
                        s_data.techTrackerOsd = s_cardBuf[e.offset + kCpuTechOsdOff] != 0 ? 1 : 0;
                    }
                }
            }
        }

        Settings* live = liveSettings();
        if (live != NULL)
        {
            s_data.general = live->general;
            s_data.display = live->display;
            s_data.osd = live->osd;
            s_osdPresets = live->osdPresets;
            s_data.techTrackerOsd = live->cpu.options.techTrackerOsd != 0 ? 1 : 0;
        }
        clampRows(kMainRows, kMainCount);
        clampRows(kSubRows, kSubCount);
    }

    static void pushLive()
    {
        Settings* live = liveSettings();
        if (live != NULL)
        {
            live->general = s_data.general;
            live->display = s_data.display;
            live->osd = s_data.osd;
            live->cpu.options.techTrackerOsd = s_data.techTrackerOsd ? 1 : 0;
        }
    }

    static void flushChanges()
    {
        if (!s_dirty) return;
        pushLive();

        if (s_newerOnCard || s_olderLayoutOnCard)
        {
            s_dirty = false;
            return;
        }
        // Keep s_dirty set while an async write (e.g. post-reset save) is in
        // flight so update()/detach() flushes the queued edit once idle.
        if (s_phase != kIdle || s_jobStale || s_job.busy())
        {
            return;
        }
        s_dirty = false;
        int w = storage::writable();
        if (w != storage::kOk)
        {
            TM_LOG("osdquick: not saved: %s\n", storage::resultText(w));
            return;
        }
        u32 nextSeq = storage::nextSequence(s_cardSeq);
        u32 outSz = 0;
        storage::freeWriteBuffer(s_writeBuf, storage::kOk);
        s_writeBuf = storage::allocWriteBuffer(storage::kSettingsFileCap);
        if (s_writeBuf == NULL)
        {
            TM_LOG("osdquick: not saved: %s\n", storage::resultText(storage::kNoMemory));
            return;
        }
        const u8* baseCard = (s_hasCard && s_cardBuf != NULL) ? s_cardBuf : NULL;
        if (!patchQuickSetupAreasInFile(baseCard, baseCard != NULL ? s_cardSize : 0, s_data,
                                        s_writeBuf, storage::kSettingsFileCap, nextSeq, outSz))
        {
            storage::freeWriteBuffer(s_writeBuf, storage::kOk);
            TM_LOG("osdquick: patch failed\n");
            return;
        }
        s_pendingSlot = static_cast<u8>(s_cardSlot ^ 1);
        s_pendingSeq = nextSeq;
        s_pendingSize = outSz;
        s_phase = kFolder;
        if (!s_job.makeFolder())
        {
            storage::freeWriteBuffer(s_writeBuf, storage::kWriteFailed);
            s_phase = kIdle;
        }
    }
#pragma dont_inline reset

    static int repeat(Repeat& r, bool down)
    {
        if (!down) { r.held = 0; return 0; }
        r.held++;
        if (r.held == 1) { r.next = kRepeatStart + 1; return 1; }
        if (r.held < r.next) return 0;
        r.next = r.held + kRepeatEvery;
        return 1;
    }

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

    static bool rowEnabled(const QuickRow& r)
    {
        if (r.source == kSrcOsd && r.offset == offsetof(OsdSettings, advantageTolerance))
        {
            return s_data.osd.frameAdvantage != 0 || s_data.osd.frameAdvantageOnHit != 0;
        }
        return true;
    }

    static u8 readRowValue(const QuickRow& r)
    {
        switch (r.source)
        {
        case kSrcOsd: return reinterpret_cast<const u8*>(&s_data.osd)[r.offset];
        case kSrcDisplay: return reinterpret_cast<const u8*>(&s_data.display)[r.offset];
        case kSrcGeneral: return reinterpret_cast<const u8*>(&s_data.general)[r.offset];
        case kSrcTechOsd: return s_data.techTrackerOsd ? 1 : 0;
        default: return 0;
        }
    }

    static void writeRowValue(const QuickRow& r, u8 v)
    {
        switch (r.source)
        {
        case kSrcOsd: reinterpret_cast<u8*>(&s_data.osd)[r.offset] = v; break;
        case kSrcDisplay: reinterpret_cast<u8*>(&s_data.display)[r.offset] = v; break;
        case kSrcGeneral: reinterpret_cast<u8*>(&s_data.general)[r.offset] = v; break;
        case kSrcTechOsd: s_data.techTrackerOsd = v ? 1 : 0; break;
        default: break;
        }
    }

    static int activeIndividualOsdCount()
    {
        int n = s_data.techTrackerOsd ? 1 : 0;
        const u8* raw = reinterpret_cast<const u8*>(&s_data.osd);
        for (int i = 0; i < 19; i++)
        {
            if (raw[kPresetOffsets[i]] != 0) n++;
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
            if (r.offset == offsetof(OsdSettings, position)) return v != osd::kPositionSides;
            if (r.offset == offsetof(OsdSettings, maxMessages)) return v != 4;
            if (r.offset == offsetof(OsdSettings, advantageTolerance)) return v != 1;
        }
        return v != 0;
    }

    static ui::style::ModalAnim s_anim;
    static u8 s_slideTick = 0;
    static u8 s_slideMax = 0;
    static s8 s_slideDir = 0;

    static inline void startSlide(u8 frames, s8 dir)
    {
        s_slideTick = frames;
        s_slideMax = frames;
        s_slideDir = dir;
    }

#pragma dont_inline on
    static void adjustRow(const QuickRow& r, int delta)
    {
        if (r.kind == kKindSub || r.kind == kKindAction) return;
        if (s_newerOnCard || s_olderLayoutOnCard || !rowEnabled(r))
        {
            sound(game::kSoundError);
            return;
        }
        int cur = readRowValue(r);
        int next = cur;
        if (r.kind == kKindToggle)
        {
            next = cur ? 0 : 1;
        }
        else
        {
            next = cur + delta;
            if (next < r.minVal) next = r.minVal;
            if (next > r.maxVal) next = r.maxVal;
        }
        if (next == cur) return;
        writeRowValue(r, static_cast<u8>(next));
        if (r.source == kSrcOsd && r.offset == offsetof(OsdSettings, preset))
        {
            applyPresetMask(static_cast<u8>(next));
            if (next >= main::kOsdPresetCustom1)
            {
                u32 slot = static_cast<u32>(next - main::kOsdPresetCustom1);
                bool empty = slot >= main::kOsdCustomSlotCount
                             || (s_osdPresets.customMask[slot] & main::kOsdCustomSavedBit) == 0u;
                s_statusNote = empty ? "Custom slot empty (save in Lab Menu > OSDs)." : NULL;
            }
            else if (!s_newerOnCard && !s_olderLayoutOnCard)
            {
                s_statusNote = NULL;
            }
        }
        else if (r.kind == kKindToggle && !(r.source == kSrcOsd && r.offset == offsetof(OsdSettings, suggestedOsds)))
        {
            s_data.osd.preset = main::kOsdPresetCustom;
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
                s_statusNote = NULL;
            }
        }
        pushLive();
        s_dirty = true;
        s_anim.hasCursor = 0;
        sound(game::kSoundMove);
    }
#pragma dont_inline reset

#pragma dont_inline on
    static void resetSettingsFromQuickSetup()
    {
        defaultQuickSetupData(s_data);
        memset(&s_osdPresets, 0, sizeof(s_osdPresets));
        s_hasCard = false;
        s_cardSize = 0;
        u8* block = services().settings();
        if (block != NULL)
        {
            // Force match's settings loader to re-initialize all 17 areas from
            // shipped defaults + the clean default file written below.
            Settings* live = reinterpret_cast<Settings*>(block + block::kSettings);
            live->magic = 0u;
            storage::State* st = storage::blockState(block);
            if (st != NULL)
            {
                st->magic = 0u;
            }
        }
        s_dirty = true;
        flushChanges();
    }

    static void handleResetAction(u8 idx)
    {
        if (s_resetArmed != static_cast<u8>(idx + 1u))
        {
            s_resetArmed = static_cast<u8>(idx + 1u);
            s_statusNote = "Press again to confirm reset.";
            sound(game::kSoundMove);
            return;
        }
        s_resetArmed = 0;
        if (idx == 0u && (s_newerOnCard || s_olderLayoutOnCard))
        {
            sound(game::kSoundError);
            return;
        }
        if (idx != 1u && !s_newerOnCard && !s_olderLayoutOnCard)
        {
            resetSettingsFromQuickSetup();
        }
        if (idx != 0u)
        {
            bests::resetAndSave(session());
            select::refreshPill();
        }
        static const char* const kNotes[3] = {
            "Settings reset (PBs & recordings kept).",
            "Personal Bests cleared (recordings kept).",
            "Settings & Personal Bests reset."
        };
        s_statusNote = kNotes[idx < 3u ? idx : 2u];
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
        s_phase = kIdle;
        s_jobStale = s_job.busy();
        s_cursor[0] = s_cursor[1] = s_cursor[2] = 0;
        s_scroll[0] = s_scroll[1] = s_scroll[2] = 0;
        memset(s_rep, 0, sizeof(s_rep));
        s_statusNote = NULL;
        ui::style::modalAnimReset(s_anim);
        s_slideTick = s_slideMax = 0;
        s_slideDir = 0;
        loadFromCardAndLive();
    }

    void detach()
    {
        finishPendingWrite();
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
        const u8* raw = reinterpret_cast<const u8*>(&s_data.osd);
        int active = s_data.techTrackerOsd > 0 ? 1 : 0;
        for (int i = 0; i < 19; i++)
        {
            if (raw[kPresetOffsets[i]] != 0)
            {
                active++;
            }
        }
        if (active == 0)
        {
            snprintf(buf, cap, "All Off");
            return false;
        }
        u8 p = s_data.osd.preset;
        if (p > main::kOsdPresetCustom && p < main::kOsdPresetCount && p != main::kOsdPresetAllOff)
        {
            snprintf(buf, cap, "%s", kPresets[p]);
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
        gfx::forgetWidths();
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
            gfx::forgetWidths();
        }
    }

    void step(int, const Input& in)
    {
        if (!s_open) return;
        s_type = in.type;
        const game::PadMap& map = game::padMap(in.type);
        int view = static_cast<int>(s_view);
        int count = 0;
        const QuickRow* rows = activeRows(count);

        bool up = (in.held & map.up) || in.stickY > kStickDeadZone;
        bool down = (in.held & map.down) || in.stickY < -kStickDeadZone;
        bool left = (in.held & game::kPadDLeft) || in.stickX < -kStickDeadZone;
        bool right = (in.held & game::kPadDRight) || in.stickX > kStickDeadZone;
        if (repeat(s_rep[0], up && !down) && s_cursor[view] > 0)
        {
            s_cursor[view]--;
            s_resetArmed = 0;
            keepVisible(view);
            sound(game::kSoundMove);
        }
        if (repeat(s_rep[1], down && !up) && s_cursor[view] + 1 < count)
        {
            s_cursor[view]++;
            s_resetArmed = 0;
            keepVisible(view);
            sound(game::kSoundMove);
        }
        const QuickRow& curRow = rows[s_cursor[view]];
        if (repeat(s_rep[2], left && !right))
        {
            adjustRow(curRow, -1);
        }
        if (repeat(s_rep[3], right && !left))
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
                gfx::forgetWidths();
                sound(game::kSoundConfirm);
                return;
            }
            if (curRow.kind == kKindAction)
            {
                handleResetAction(curRow.offset);
                return;
            }
            if (curRow.kind == kKindToggle)
            {
                adjustRow(curRow, 1);
            }
            else
            {
                int cur = readRowValue(curRow);
                int next = cur >= curRow.maxVal ? curRow.minVal : cur + 1;
                adjustRow(curRow, next - cur);
            }
            return;
        }
        if ((in.pressed & map.back) != 0)
        {
            if (s_resetArmed != 0)
            {
                s_resetArmed = 0;
                if (!s_newerOnCard && !s_olderLayoutOnCard)
                {
                    s_statusNote = NULL;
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
                gfx::forgetWidths();
                sound(game::kSoundBack);
                return;
            }
            flushChanges();
            s_open = false;
            sound(game::kSoundMove);
            TM_LOG("osdquick: closed\n");
        }
    }

    void update()
    {
        int result = storage::kOk;
        int status = 0;
        if (s_jobStale)
        {
            if (s_job.poll(result, status))
            {
                s_jobStale = false;
                if (s_dirty) flushChanges();
            }
            return;
        }
        if (s_phase == kIdle || !s_job.poll(result, status)) return;
        if (s_phase == kFolder)
        {
            s_phase = kWrite;
            if (s_writeBuf == NULL || !s_job.write(kNames[s_pendingSlot], s_writeBuf, s_pendingSize))
            {
                storage::freeWriteBuffer(s_writeBuf, storage::kWriteFailed);
                s_phase = kIdle;
            }
            return;
        }
        completeWrite(result, status, true);
        if (s_dirty) flushChanges();
    }

#pragma dont_inline on
    static void drawQuickRowsLayer(const QuickRow* rows, int drawStart, int drawEnd, int cursor, float rowTop,
                                   float rowH, float rowPitch, float scrollY, float nameX, float nameMaxW,
                                   float pillLeft43, float pillRight43, float pillCenter, float valMaxW, float rowScale,
                                   float capOff, int passMode, float lensTop, float lensBot, float paneAlpha)
    {
        using namespace ui::style;
        bool fade = paneAlpha < 0.999f;
        // Sub-pass 1: value pills and arrows (quads/tris).
        for (int idx = drawStart; idx < drawEnd; idx++)
        {
            float y = rowTop + static_cast<float>(idx) * rowPitch - scrollY;
            if (passMode == 2 && (y + rowH <= lensTop || y >= lensBot))
            {
                continue;
            }
            const QuickRow& row = rows[idx];
            bool sel = passMode == 2 ? true : (passMode == 0 && idx == cursor);
            if (row.kind == kKindSub)
            {
                float midY = y + rowH * 0.5f;
                float r = cx(pillRight43 - 10.0f);
                gfx::Rgba cc = sel ? kLabGoldInk : kLabMutedText;
                if (fade) cc = scaleAlpha(cc, paneAlpha);
                gfx::fillTri(r - gw(5.0f), midY, r - gw(11.0f), midY - 4.0f, r - gw(11.0f), midY + 4.0f, cc);
                continue;
            }
            if (row.kind == kKindAction)
            {
                if (s_resetArmed == static_cast<u8>(row.offset + 1u))
                {
                    drawValuePill(pillLeft43, pillRight43, y, rowH, false, true, sel);
                }
                continue;
            }
            bool on = rowEnabled(row);
            bool isHi = quickRowHighlighted(row, readRowValue(row));
            drawValuePill(pillLeft43, pillRight43, y, rowH, isHi, on, sel);
            if (sel && on)
            {
                gfx::Rgba ac = isHi ? kLabFocusGold : kLabGoldInk;
                drawValueArrows(pillLeft43, pillRight43, y, rowH, fade ? scaleAlpha(ac, paneAlpha) : ac);
            }
        }
        // Sub-pass 2: labels and values (text).
        for (int idx = drawStart; idx < drawEnd; idx++)
        {
            float y = rowTop + static_cast<float>(idx) * rowPitch - scrollY;
            if (passMode == 2 && (y + rowH <= lensTop || y >= lensBot))
            {
                continue;
            }
            const QuickRow& row = rows[idx];
            bool sel = passMode == 2 ? true : (passMode == 0 && idx == cursor);
            bool on = rowEnabled(row);
            u8 v = readRowValue(row);
            bool isHi = quickRowHighlighted(row, v);
            float ty = textYForCap(y + capOff, rowScale);
            gfx::Rgba nameCol = sel ? (on ? kLabGoldInk : kLabGoldInkMuted) : (on ? kText : kTextDisabled);
            if (fade) nameCol = scaleAlpha(nameCol, paneAlpha);
            drawFitText(nameX, ty, row.name, nameCol, rowScale, nameMaxW);

            char buf[24];
            const char* valTxt = buf;
            if (row.kind == kKindSub)
            {
                if (row.offset == kViewAllOsds)
                {
                    int cnt = activeIndividualOsdCount();
                    snprintf(buf, sizeof(buf), cnt > 0 ? "%d Active" : "All Off", cnt);
                    gfx::Rgba valCol = sel ? kLabGoldInk : kLabMutedText;
                    if (fade) valCol = scaleAlpha(valCol, paneAlpha);
                    float tw = gfx::textWidth(buf, rowScale);
                    float maxW = valMaxW - gw(20.0f);
                    float sx = (tw > maxW && tw > 0.0f) ? (rowScale * maxW / tw) : rowScale;
                    if (tw > maxW) tw = maxW;
                    gfx::text(cx(pillRight43 - 25.0f) - tw, ty, buf, valCol, sx, rowScale);
                }
                continue;
            }
            if (row.kind == kKindAction)
            {
                if (s_resetArmed == static_cast<u8>(row.offset + 1u))
                {
                    gfx::Rgba valCol = sel ? kLabConfirmInkOnGold : kLabFocusGold;
                    if (fade) valCol = scaleAlpha(valCol, paneAlpha);
                    const char* confirmTxt = s_type == gfPadType::WIIMOTE ? "2: Confirm" : "A: Confirm";
                    drawFitText(pillCenter, ty, confirmTxt, valCol, rowScale, valMaxW, true);
                }
                continue;
            }
            if (row.kind == kKindToggle)
            {
                valTxt = v != 0 ? "On" : "Off";
            }
            else if (row.kind == kKindInt)
            {
                snprintf(buf, sizeof(buf),
                         (row.source == kSrcOsd && row.offset == offsetof(OsdSettings, advantageTolerance)) ? "%uf"
                                                                                                           : "%u",
                         static_cast<unsigned>(v));
            }
            else
            {
                if (row.source == kSrcOsd && row.offset == offsetof(OsdSettings, preset)
                    && v >= main::kOsdPresetCustom1 && v < main::kOsdPresetCount)
                {
                    u32 slot = static_cast<u32>(v - main::kOsdPresetCustom1);
                    if ((s_osdPresets.customMask[slot] & main::kOsdCustomSavedBit) == 0u)
                    {
                        snprintf(buf, sizeof(buf), "Custom %u (Empty)", static_cast<unsigned>(slot + 1u));
                        valTxt = buf;
                    }
                    else
                    {
                        valTxt = row.labels[v];
                    }
                }
                else
                {
                    valTxt = (v <= row.maxVal && row.labels != NULL) ? row.labels[v] : "?";
                }
            }
            gfx::Rgba valCol = on ? ((sel && !isHi) ? kLabGoldInk : kLabWhiteText) : kTextDisabled;
            if (fade) valCol = scaleAlpha(valCol, paneAlpha);
            drawFitText(pillCenter, ty, valTxt, valCol, rowScale, valMaxW, true);
        }
    }
#pragma dont_inline reset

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
        const float inL43 = kFrame.left43 + kLabBorder;
        const float inR43 = kFrame.right43 - kLabBorder;
        const float inTop = kFrame.topY + dy + kLabBorder;
        const float inBot = kFrame.botY + dy - kLabBorder;
        const float bodyTop = kFrame.hdrBot + dy + kFibHair;
        const float descTop = kFrame.descTop + dy;
        const float footTop = kFrame.footTop + dy;
        const char* title = s_view == kViewAllOsds ? "All OSDs"
                          : (s_view == kViewResetData ? "Reset Data" : "Quick Setup");
        drawModalFrame(kFrame, title, dy, alpha);

        float hdrMid = (inTop + kFrame.hdrBot + dy) * 0.5f;
        const char* sub = s_statusNote != NULL ? s_statusNote : "Saves to SD on exit";
        float subScale = scaleForCap(kTypeMeta);
        float subW = gfx::textWidth(sub, subScale);
        float subMax = w(inR43 - kFrame.ribbonRight43 - kFibPad);
        float subDrawW = subW > subMax ? subMax : subW;
        drawFitText(cx(inR43 - kFibPad) - subDrawW, textYForCap(hdrMid - kTypeMeta * 0.5f, subScale), sub,
                    s_statusNote != NULL ? kLabFocusGold : kLabMutedText, subScale, subMax);

        int view = static_cast<int>(s_view);
        int rowCount = 0;
        const QuickRow* rows = activeRows(rowCount);
        int cursor = s_cursor[view];
        int scroll = s_scroll[view];

        const float rowH = 25.0f;
        const float rowPitch = rowH + kFibTight;
        const float rowTop = bodyTop + 20.0f;
        float sxOff = 0.0f;
        float paneAlpha = 1.0f;
        if (s_slideTick > 0 && s_slideMax > 0)
        {
            float frac = static_cast<float>(s_slideMax + 1 - s_slideTick) / static_cast<float>(s_slideMax);
            bool exitSlide = s_slideDir < 0;
            float ease = exitSlide ? easeOutQuart(frac) : easeOutCubic(frac);
            sxOff = snapPx(static_cast<float>(s_slideDir) * (1.0f - ease) * (exitSlide ? 10.0f : 14.0f));
            float minA = exitSlide ? 0.55f : 0.45f;
            paneAlpha = minA + (1.0f - minA) * ease;
            s_slideTick--;
            if (s_slideTick == 0)
            {
                sxOff = 0.0f;
                paneAlpha = 1.0f;
            }
        }
        const float hlLeft43 = inL43 + kFibGap + sxOff;
        const float sbX43 = inR43 - kFibGap - kFibGap;
        const float hlRight43 = sbX43 - kFibTight + sxOff;
        const float nameX = cx(hlLeft43 + 26.0f);
        const float nameMaxW = w(257.0f);
        const float pillLeft43 = 384.0f + sxOff;
        const float pillRight43 = hlRight43;
        const float pillCenter = (cx(pillLeft43) + cx(pillRight43)) * 0.5f;
        const float valMaxW = w(132.0f);
        float capOff = (rowH - kLabRowCap) * 0.5f;

        float targetScrollY = static_cast<float>(scroll) * rowPitch;
        float scrollY = modalAnimScroll(s_anim, targetScrollY);
        bool scrolling = (scrollY < targetScrollY - 0.25f || scrollY > targetScrollY + 0.25f);
        float drawScrollY = scrolling ? scrollY : targetScrollY;

        int drawStart = scroll;
        int drawEnd = scroll + kVisibleRows;
        if (scrolling)
        {
            drawStart = static_cast<int>(drawScrollY / rowPitch) - 1;
            if (drawStart < 0) drawStart = 0;
            drawEnd = drawStart + kVisibleRows + 3;
        }
        if (drawEnd > rowCount) drawEnd = rowCount;

        bool hasBar = (cursor >= scroll && cursor < scroll + kVisibleRows && cursor < rowCount);
        bool barGliding = false;
        float barY = 0.0f;
        float stripeR = 0.0f;
        if (hasBar)
        {
            float targetY = (kFrame.hdrBot + kFibHair + 20.0f) + (cursor - scroll) * rowPitch;
            float animY = modalAnimCursor(s_anim, targetY);
            barGliding = (animY < targetY - 0.25f || animY > targetY + 0.25f);
            barY = (barGliding ? animY : snapPx(targetY)) + dy;
            const QuickRow& selRow = rows[cursor];
            stripeR = (selRow.kind == kKindSub
                       || (selRow.kind == kKindAction && s_resetArmed != static_cast<u8>(selRow.offset + 1u)))
                          ? (hlRight43 - 18.0f)
                          : (pillLeft43 + 4.5f);
        }

        gfx::ScissorState listSc;
        bool listClipped = false;
        bool listVisible = true;
        if (scrolling || sxOff != 0.0f)
        {
            listClipped = gfx::pushScissor(cx(inL43), bodyTop, cx(sbX43 - 2.0f), descTop, listSc);
            listVisible = listClipped;
        }
        if (listVisible)
        {
            setBarAlpha(paneAlpha);
            for (int idx = drawStart; idx < drawEnd; idx++)
            {
                float y = rowTop + static_cast<float>(idx) * rowPitch - drawScrollY;
                drawSlantBar(hlLeft43, hlRight43, y, rowH, false, kLabRowSlateTop, kLabRowSlateBot, kLabRowSlateEdge);
            }
            bool lensPass = hasBar && (barGliding || scrolling);
            if (lensPass)
            {
                drawQuickRowsLayer(rows, drawStart, drawEnd, cursor, rowTop, rowH, rowPitch, drawScrollY, nameX,
                                   nameMaxW, pillLeft43, pillRight43, pillCenter, valMaxW, rowScale, capOff, 1, 0.0f,
                                   0.0f, paneAlpha);
            }
            if (hasBar)
            {
                drawGoldBar(hlLeft43, hlRight43, barY, rowH, 8.5f, false, stripeR);
            }
            if (lensPass)
            {
                gfx::ScissorState lensSc;
                if (gfx::pushScissor(0.0f, barY, 640.0f, barY + rowH, lensSc))
                {
                    drawQuickRowsLayer(rows, drawStart, drawEnd, cursor, rowTop, rowH, rowPitch, drawScrollY, nameX,
                                       nameMaxW, pillLeft43, pillRight43, pillCenter, valMaxW, rowScale, capOff, 2,
                                       barY, barY + rowH, paneAlpha);
                    gfx::popScissor(lensSc);
                }
            }
            else
            {
                drawQuickRowsLayer(rows, drawStart, drawEnd, cursor, rowTop, rowH, rowPitch, drawScrollY, nameX,
                                   nameMaxW, pillLeft43, pillRight43, pillCenter, valMaxW, rowScale, capOff, 0, 0.0f,
                                   0.0f, paneAlpha);
            }
            setBarAlpha(1.0f);
        }
        if (listClipped)
        {
            gfx::popScissor(listSc);
        }

        drawScrollBarFloat(sbX43, rowTop, (kVisibleRows - 1) * rowPitch + rowH, rowCount, drawScrollY / rowPitch,
                           kVisibleRows, kLabDivider, kLabTealTop, kLabTealBot);

        const char* help = "Toggle individual OSDs, Max OSDs, or Tolerance.";
        if (s_view == kViewMain && cursor >= 0 && cursor < kMainCount)
        {
            help = kMainHelp[cursor];
        }
        else if (s_view == kViewResetData && cursor >= 0 && cursor < kResetCount)
        {
            help = kResetHelp[cursor];
        }
        float hScale = scaleForCap(kTypeMeta);
        float hy = textYForCap(descTop + kFibHair + (footTop - descTop - kFibHair - kTypeMeta) * 0.5f, hScale);
        drawFitText(cx(inL43 + kFibPad), hy, help, kLabDescText, hScale, w(inR43 - inL43 - 2.0f * kFibPad));

        const char* okGlyph = s_type == gfPadType::WIIMOTE ? "2" : "A";
        const char* backGlyph = s_type == gfPadType::WIIMOTE ? "1" : "B";
        float fy = footTop + kFibHair + (inBot - (footTop + kFibHair)) * 0.5f;
        float fx = cx(inL43 + kFibPad);
        u8 flags = kBadgeRound | kBadgeTightGap;
        const char* okLabel = rows[cursor].kind == kKindSub
                                  ? "Open"
                                  : (rows[cursor].kind == kKindAction ? (s_resetArmed != 0 ? "Confirm" : "Select")
                                                                      : "Toggle / Cycle");
        const char* backLabel = s_view != kViewMain ? "Back"
                              : ((s_newerOnCard || s_olderLayoutOnCard) ? "Back" : "Back & Save");
        FooterBadgeItem foot[2] = {
            {okGlyph, okLabel, kBtnA, flags, kLabMutedText},
            {backGlyph, backLabel, kBtnB, flags, kLabMutedText}
        };
        drawFooterBadges(fx, fy, 17.0f, foot, 2);
    }
}
}
}
