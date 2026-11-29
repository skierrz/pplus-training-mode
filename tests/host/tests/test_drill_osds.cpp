// Pure per-drill/scenario saved OSD delta engine (src/main/ui/suggested_osds.h),
// Area 18 (kAreaDrillOsds) SD storage round-trip, sanitization, silent v2
// migration, and live P_OSD_INDIVIDUAL summary reporting.
#include <memory.h>
#include <stddef.h>
#include <string.h>

#include "extra/menu_summaries.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/notice.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/menu.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/suggested_osds.h"
#include "shared/block_layout.h"
#include "shared/drill_session.h"
#include "shared/interface.h"

using namespace tm;
using main::Settings;

namespace {
    const char kFileA[] = "settings-a.bin";
    const char kFileB[] = "settings-b.bin";

    u8* bootStorage()
    {
        storage::detach();
        host::log::clear();
        storage::noticeClear();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        memset(ui::menuScratch(), 0, ui::kScratchBytes);
        main::loadSettings(block);
        storage::attach(block);
        return block;
    }

    void closeAndFlush()
    {
        storage::settingsMenuClosed();
        for (int i = 0; i < 4; i++)
        {
            storage::onRender(host::fakes::match());
        }
    }

    Settings freshDefaults()
    {
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        memset(ui::menuScratch(), 0, ui::kScratchBytes);
        main::loadSettings(block);
        return main::settings();
    }
}

TEST(drill_osds, block_layout_settings_abi_and_area18_bounds)
{
    CHECK_EQ(6, static_cast<int>(iface::kVersion));
    CHECK_EQ(1024, static_cast<int>(iface::kSettingsBlockSize));
    CHECK_EQ(0, static_cast<int>(block::kSettings));
    CHECK_EQ(768, static_cast<int>(block::kSettingsEnd));
    CHECK_EQ(768, static_cast<int>(block::kStorageState));
    CHECK_EQ(784, static_cast<int>(block::kStorageStateEnd));
    CHECK_EQ(784, static_cast<int>(block::kStorageHandoff));
    CHECK_EQ(832, static_cast<int>(block::kStorageHandoffEnd));
    CHECK_EQ(832, static_cast<int>(block::kDrillSession));
    CHECK_EQ(1024, static_cast<int>(block::kDrillSessionEnd));
    CHECK_EQ(1024, static_cast<int>(storage::kSettingsFileCap));
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));

    CHECK_EQ(17, static_cast<int>(main::kDrillOsdDrillCount));
    CHECK_EQ(9, static_cast<int>(main::kDrillOsdScenarioCount));
    CHECK_EQ(28, static_cast<int>(main::kDrillOsdSlotCount));
    CHECK_EQ(8u, static_cast<u32>(sizeof(main::DrillOsdSlot)));
    CHECK_EQ(224u, static_cast<u32>(sizeof(main::DrillOsdSettings)));
    CHECK_EQ(480u, static_cast<u32>(offsetof(Settings, drillOsds)));
    CHECK_EQ(704u, static_cast<u32>(sizeof(Settings)));

    CHECK_EQ(18, static_cast<int>(storage::kAreaDrillOsds));
    CHECK_EQ(18, static_cast<int>(storage::kAreaLast));
    CHECK_EQ(0x7FFFEu, storage::kAllAreas);

    u16 off = 0;
    u16 sz = 0;
    REQUIRE(storage::areaBounds(storage::kAreaDrillOsds, off, sz));
    CHECK_EQ(480u, static_cast<u32>(off));
    CHECK_EQ(224u, static_cast<u32>(sz));
}

TEST(drill_osds, slot_mapping_covers_drills_scenarios_and_lab)
{
    CHECK_EQ(-1, ui::drillOsdSlot(drills::kDrillNone, ui::pages::kPresetOff));
    CHECK_EQ(-1, ui::drillOsdSlot(18, ui::pages::kPresetOff));
    CHECK_EQ(-1, ui::drillOsdSlot(0, 10));
    CHECK_EQ(-1, ui::drillOsdSlot(255, 255));

    for (u8 d = 1; d <= main::kDrillOsdDrillCount; d++)
    {
        CHECK_EQ(static_cast<int>(d - 1), ui::drillOsdSlot(d, ui::pages::kPresetOff));
        // Active drill takes precedence over any scenario preset.
        CHECK_EQ(static_cast<int>(d - 1), ui::drillOsdSlot(d, ui::pages::kPresetShieldPressure));
    }
    for (u8 sc = 1; sc <= main::kDrillOsdScenarioCount; sc++)
    {
        CHECK_EQ(static_cast<int>(main::kDrillOsdDrillCount + sc - 1), ui::drillOsdSlot(drills::kDrillNone, sc));
    }
    CHECK_EQ(25, ui::drillOsdSlot(drills::kDrillNone, ui::pages::kPresetMultiHitSdi));
}

TEST(drill_osds, home_lab_mask_offsets_and_preset_matching)
{
    Settings s = freshDefaults();
    CHECK_EQ(0u, ui::homeLabOsdMask(s));

    // Verify every single bit 0..19 round-trips through Settings and matches osdBitForOffset.
    for (int bit = 0; bit < ui::kOsdToggleCount; bit++)
    {
        u32 m = 1u << bit;
        ui::writeHomeLabOsdMask(s, m);
        CHECK_EQ(m, ui::homeLabOsdMask(s));
        CHECK_EQ(bit, ui::osdBitForOffset(ui::osdToggleOffsets()[bit]));
    }
    // Spot-check bit 0 (wavedash), bit 4 (frameAdvantage), and bit 19 (cpu.options.techTrackerOsd).
    ui::writeHomeLabOsdMask(s, ui::kSugWavedash | ui::kSugFrameAdvantage | ui::kSugTechTracker);
    CHECK_EQ(1, static_cast<int>(s.osd.wavedash));
    CHECK_EQ(1, static_cast<int>(s.osd.frameAdvantage));
    CHECK_EQ(1, static_cast<int>(s.cpu.options.techTrackerOsd));
    CHECK_EQ(0, static_cast<int>(s.osd.lCancel));
    CHECK_EQ(0, static_cast<int>(s.osd.itemThrow));
    CHECK_EQ(0, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.wavedash))));
    CHECK_EQ(4, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.frameAdvantage))));
    CHECK_EQ(19, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, cpu.options.techTrackerOsd))));

    // Non-OSD offsets return -1.
    CHECK_EQ(-1, ui::osdBitForOffset(0));
    CHECK_EQ(-1, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, general.ledgeHud))));
    CHECK_EQ(-1, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.advantageTolerance))));
    CHECK_EQ(-1, ui::osdBitForOffset(static_cast<u16>(offsetof(Settings, osd.suggestedOsds))));
    CHECK_EQ(-1, ui::osdBitForOffset(0xFFFFu));

    // Built-in presets and custom preset slot validation.
    bool valid = false;
    CHECK_EQ(0x0003Fu, ui::osdPresetMask(main::kOsdPresetEssentials, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0x83B47u, ui::osdPresetMask(main::kOsdPresetMovement, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0x2C498u, ui::osdPresetMask(main::kOsdPresetDefense, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0x00000u, ui::osdPresetMask(main::kOsdPresetAllOff, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0u, ui::osdPresetMask(main::kOsdPresetCustom, s.osdPresets, &valid));
    CHECK(!valid);
    CHECK_EQ(0u, ui::osdPresetMask(main::kOsdPresetCustom1, s.osdPresets, &valid));
    CHECK(!valid);
    CHECK_EQ(0u, ui::osdPresetMask(99, s.osdPresets, &valid));
    CHECK(!valid);

    const u32 c1 = ui::kSugPowershield | ui::kSugTechTracker;
    const u32 c2 = ui::kSugWavedash | ui::kSugSdi;
    s.osdPresets.customMask[0] = main::kOsdCustomSavedBit | c1;
    s.osdPresets.customMask[1] = main::kOsdCustomSavedBit | c2;
    s.osdPresets.customMask[2] = main::kOsdCustomSavedBit | 0x00000u; // saved empty mask
    CHECK_EQ(c1, ui::osdPresetMask(main::kOsdPresetCustom1, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(c2, ui::osdPresetMask(main::kOsdPresetCustom2, s.osdPresets, &valid));
    CHECK(valid);
    CHECK_EQ(0u, ui::osdPresetMask(main::kOsdPresetCustom3, s.osdPresets, &valid));
    CHECK(valid);

    // Preset matching precedence: All Off / Essentials / Movement / Defense, then Custom 1..3, else Custom.
    CHECK_EQ(static_cast<int>(main::kOsdPresetAllOff), static_cast<int>(ui::matchOsdPresetForMask(0x00000u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetEssentials), static_cast<int>(ui::matchOsdPresetForMask(0x0003Fu, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetMovement), static_cast<int>(ui::matchOsdPresetForMask(0x83B47u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetDefense), static_cast<int>(ui::matchOsdPresetForMask(0x2C498u, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom1), static_cast<int>(ui::matchOsdPresetForMask(c1, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom2), static_cast<int>(ui::matchOsdPresetForMask(c2, s.osdPresets)));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom),
             static_cast<int>(ui::matchOsdPresetForMask(ui::kSugItemThrow, s.osdPresets)));
}

TEST(drill_osds, effective_mask_display_states_and_toggling)
{
    Settings s = freshDefaults();
    // Home Lab has L-Cancel (bit 1) On; Wavedash drill suggests Wavedash (bit 0).
    s.osd.lCancel = 1;
    CHECK_EQ(ui::kSugLCancel, ui::effectiveOsdMask(s, drills::kDrillNone, ui::pages::kPresetOff));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, -1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, ui::pages::kPresetOff, 20));

    // In Wavedash drill: Wavedash is Auto, L-Cancel is On (from Home Lab), Fastfall (bit 12) is Off.
    const u8 wd = drills::kDrillWavedash;
    const u8 noSc = ui::pages::kPresetOff;
    CHECK_EQ(ui::kSugWavedash | ui::kSugLCancel, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(ui::kOsdDispAuto, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 1));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 12));

    // 1. Toggle suggested Wavedash (Auto -> Off): sets mutedMask bit 0, leaves Home Lab untouched.
    ui::toggleOsdBit(s, wd, noSc, 0);
    CHECK_EQ(ui::kSugLCancel, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(0u, s.drillOsds.slots[0].addedMask);
    CHECK_EQ(ui::kSugWavedash, s.drillOsds.slots[1].mutedMask); // slot 1 == kDrillWavedash - 1
    CHECK_EQ(0, static_cast<int>(s.osd.wavedash));

    // Toggle Wavedash again (Off -> Auto): clears mutedMask cleanly back to zero delta.
    ui::toggleOsdBit(s, wd, noSc, 0);
    CHECK_EQ(ui::kOsdDispAuto, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(0u, s.drillOsds.slots[1].addedMask);
    CHECK_EQ(0u, s.drillOsds.slots[1].mutedMask);

    // 2. Toggle Home Lab L-Cancel off inside Wavedash drill: mutes in drill, keeps Home Lab On!
    ui::toggleOsdBit(s, wd, noSc, 1);
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 1));
    CHECK_EQ(ui::kSugWavedash, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(1, static_cast<int>(s.osd.lCancel));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, drills::kDrillNone, noSc, 1));

    // 3. Toggle Fastfall (bit 12) on inside Wavedash drill: sets addedMask, keeps Home Lab Off!
    ui::toggleOsdBit(s, wd, noSc, 12);
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 12));
    CHECK_EQ(ui::kSugWavedash | ui::kSugFastfall, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(0, static_cast<int>(s.osd.fastfall));
    CHECK_EQ(ui::kSugFastfall, s.drillOsds.slots[1].addedMask);
    CHECK_EQ(ui::kSugLCancel, s.drillOsds.slots[1].mutedMask);
    CHECK_EQ(0u, s.drillOsds.slots[1].addedMask & s.drillOsds.slots[1].mutedMask);

    // 4. Turning suggestedOsds globally Off hides Auto suggested bits while preserving per-drill additions & mutes.
    s.osd.suggestedOsds = 0;
    CHECK_EQ(ui::kSugFastfall, ui::effectiveOsdMask(s, wd, noSc));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 1));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 12));
    s.osd.suggestedOsds = 1;

    // 5. Re-enabling a muted OSD in General Lab clears its muted bit across all drills!
    // First mute Wavedash in Wavedash drill and L-Cancel in Shield Pressure scenario.
    ui::toggleOsdBit(s, wd, noSc, 0); // mute Wavedash in drill 2
    const u8 sp = ui::pages::kPresetShieldPressure;
    ui::toggleOsdBit(s, drills::kDrillNone, sp, 4); // mute Shield Advantage in Shield Pressure
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, sp, 4));

    // In General Lab, turn Wavedash (bit 0) ON -> sets preset Custom and unmutes Wavedash everywhere,
    // without disturbing Shield Pressure's mute on Shield Advantage (bit 4).
    s.osd.preset = main::kOsdPresetEssentials;
    ui::toggleOsdBit(s, drills::kDrillNone, noSc, 0);
    CHECK_EQ(1, static_cast<int>(s.osd.wavedash));
    CHECK_EQ(static_cast<int>(main::kOsdPresetCustom), static_cast<int>(s.osd.preset));
    CHECK_EQ(ui::kOsdDispOn, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, drills::kDrillNone, sp, 4));

    // Turning a bit OFF in General Lab must NOT unmute suggested bits muted inside drills,
    // while clearing dangling mutes on drills that do not suggest that bit.
    ui::toggleOsdBit(s, wd, noSc, 0); // mute Wavedash in Wavedash drill (suggested!)
    ui::toggleOsdBit(s, drills::kDrillNone, sp, 0); // mute Wavedash in Shield Pressure (not suggested)
    int spSlot = ui::drillOsdSlot(drills::kDrillNone, sp);
    CHECK((s.drillOsds.slots[spSlot].mutedMask & 1u) != 0u);
    ui::toggleOsdBit(s, drills::kDrillNone, noSc, 0); // turn Wavedash OFF in Lab
    CHECK_EQ(0, static_cast<int>(s.osd.wavedash));
    CHECK_EQ(ui::kOsdDispOff, ui::osdDisplayState(s, wd, noSc, 0));
    CHECK_EQ(0u, s.drillOsds.slots[spSlot].mutedMask & 1u);
}

TEST(drill_osds, apply_scope_mask_and_reset_helpers)
{
    Settings s = freshDefaults();
    // Home Lab has Essentials (0x0003Fu).
    ui::applyOsdMaskToScope(s, drills::kDrillNone, ui::pages::kPresetOff, 0x0003Fu);
    CHECK_EQ(0x0003Fu, ui::homeLabOsdMask(s));

    // Apply Movement (0x83B47u) inside Shield Pressure scenario (suggests Frame Adv | Act OoS = 0x18).
    const u8 sp = ui::pages::kPresetShieldPressure;
    const int spSlot = ui::drillOsdSlot(drills::kDrillNone, sp);
    REQUIRE(spSlot == 20); // 17 + 4 - 1
    ui::applyOsdMaskToScope(s, drills::kDrillNone, sp, 0x83B47u);
    CHECK_EQ(0x83B47u, ui::effectiveOsdMask(s, drills::kDrillNone, sp));
    // Home Lab is untouched (still Essentials).
    CHECK_EQ(0x0003Fu, ui::homeLabOsdMask(s));
    // Added and muted masks are disjoint and minimal.
    CHECK_EQ(0u, s.drillOsds.slots[spSlot].addedMask & s.drillOsds.slots[spSlot].mutedMask);
    CHECK_EQ(0x83B47u & ~0x0003Fu, s.drillOsds.slots[spSlot].addedMask);
    CHECK_EQ(0x0003Fu & ~0x83B47u, s.drillOsds.slots[spSlot].mutedMask);

    // Applying Defense (0x2C498u) in General Lab writes Home Lab and clears those bits from Shield Pressure's mutedMask.
    ui::applyOsdMaskToScope(s, drills::kDrillNone, ui::pages::kPresetOff, 0x2C498u);
    CHECK_EQ(0x2C498u, ui::homeLabOsdMask(s));
    CHECK_EQ(0u, s.drillOsds.slots[spSlot].mutedMask & 0x2C498u);

    // Apply All Off inside Ledgedash drill, then reset ONLY Ledgedash slot.
    ui::applyOsdMaskToScope(s, drills::kDrillLedgedash, ui::pages::kPresetOff, 0u);
    CHECK_EQ(0u, ui::effectiveOsdMask(s, drills::kDrillLedgedash, ui::pages::kPresetOff));
    ui::resetDrillOsdSlot(s, drills::kDrillNone, ui::pages::kPresetOff); // no-op in Lab
    CHECK_EQ(0u, ui::effectiveOsdMask(s, drills::kDrillLedgedash, ui::pages::kPresetOff));
    ui::resetDrillOsdSlot(s, drills::kDrillLedgedash, ui::pages::kPresetOff);
    CHECK_EQ(0x2C498u | ui::kSugLedgedashInfo, ui::effectiveOsdMask(s, drills::kDrillLedgedash, ui::pages::kPresetOff));
    // Shield Pressure slot still has its own delta until resetAllDrillOsds.
    CHECK(s.drillOsds.slots[spSlot].addedMask != 0u);
    ui::resetAllDrillOsds(s);
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, s.drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, s.drillOsds.slots[i].mutedMask);
    }
}

TEST(drill_osds, active_effective_mask_and_individual_osd_summary)
{
    bootStorage();
    Settings& s = main::settings();
    char buf[32];

    // General Lab default: All Off.
    CHECK_EQ(0u, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "All Off") == 0);

    // Enter Shield Pressure scenario (suggests Frame Adv + Act OoS = 2 Active).
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetShieldPressure;
    CHECK_EQ(ui::kSugFrameAdvantage | ui::kSugActOos, ui::activeEffectiveOsdMask(s, true));
    // When extra module is not loaded, falls back strictly to Home Lab mask.
    CHECK_EQ(0u, ui::activeEffectiveOsdMask(s, false));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "2 Active") == 0);

    // Mute Shield Advantage inside Shield Pressure -> 1 Active.
    ui::toggleOsdBit(s, drills::kDrillNone, ui::pages::kPresetShieldPressure, 4);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "1 Active") == 0);

    // Add Powershield + P+ Tech OSD inside Shield Pressure -> 3 Active.
    ui::toggleOsdBit(s, drills::kDrillNone, ui::pages::kPresetShieldPressure, 7);
    ui::toggleOsdBit(s, drills::kDrillNone, ui::pages::kPresetShieldPressure, 19);
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "3 Active") == 0);

    // Switch to Wavedash drill (takes precedence over scenario): suggests Wavedash = 1 Active.
    ui::pages::practiceMenuState()->activeDrill = drills::kDrillWavedash;
    CHECK_EQ(ui::kSugWavedash, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "1 Active") == 0);

    // Mute Wavedash in Wavedash drill -> All Off!
    ui::toggleOsdBit(s, drills::kDrillWavedash, ui::pages::kPresetShieldPressure, 0);
    CHECK_EQ(0u, ui::activeEffectiveOsdMask(s, true));
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "All Off") == 0);

    // Return to General Lab -> Home Lab still All Off.
    ui::pages::practiceMenuState()->activeDrill = drills::kDrillNone;
    ui::pages::scenarioMenuState()->preset = ui::pages::kPresetOff;
    CHECK(strcmp(extra::menuSubmenuSummary(ui::pages::P_OSD_INDIVIDUAL, buf, sizeof(buf)), "All Off") == 0);

    storage::detach();
}

TEST(drill_osds, storage_round_trip_sanitization_and_partial_reset)
{
    host::card::reset();
    bootStorage();

    // Populate drill and scenario deltas and persist to SD.
    main::settings().osd.lCancel = 1;
    ui::toggleOsdBit(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff, 0);  // mute Wavedash
    ui::toggleOsdBit(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff, 14); // add SDI
    ui::applyOsdMaskToScope(main::settings(), drills::kDrillNone, ui::pages::kPresetGrabEscape,
                            ui::kSugGrabBreakout | ui::kSugTechTracker);
    closeAndFlush();
    REQUIRE(host::card::has(kFileA));
    storage::detach();

    // Cold reboot reloads Area 18 cleanly without notice.
    bootStorage();
    CHECK(!storage::noticeActive());
    CHECK_LOG("18 areas, 0 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(1, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(ui::kSugLCancel | ui::kSugSdi,
             ui::effectiveOsdMask(main::settings(), drills::kDrillWavedash, ui::pages::kPresetOff));
    CHECK_EQ(ui::kSugGrabBreakout | ui::kSugTechTracker,
             ui::effectiveOsdMask(main::settings(), drills::kDrillNone, ui::pages::kPresetGrabEscape));

    // Corrupt bits >= 20 and overlapping added/muted bits are sanitized cleanly.
    main::settings().drillOsds.slots[5].addedMask = 0xFFF0000Fu;
    main::settings().drillOsds.slots[5].mutedMask = 0xFFF00003u;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(0x0000Cu, main::settings().drillOsds.slots[5].addedMask);
    CHECK_EQ(0x00003u, main::settings().drillOsds.slots[5].mutedMask);

    // Partial reset of kAreaDrillOsds clears all 28 drill slots while keeping Home Lab L-Cancel intact.
    CHECK(main::resetSettingsArea(storage::kAreaDrillOsds));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.lCancel));
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].mutedMask);
    }

    // Wrong generation on Area 18 triggers older-version notice (not treated as silent upgrade).
    storage::detach();
    u8* raw = host::card::data(kFileA);
    storage::SettingsHead* hd = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
    storage::AreaEntry* tbl =
        reinterpret_cast<storage::AreaEntry*>(raw + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
    bool bumped = false;
    for (u16 i = 0; i < hd->areaCount; i++)
    {
        if (tbl[i].id == storage::kAreaDrillOsds)
        {
            tbl[i].generation = 2;
            bumped = true;
            break;
        }
    }
    REQUIRE(bumped);
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    bootStorage();
    CHECK(storage::noticeActive());
    CHECK_LOG("17 areas, 0 with new fields, 1 at defaults, 0 unknown");
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].mutedMask);
    }
    storage::detach();
}
