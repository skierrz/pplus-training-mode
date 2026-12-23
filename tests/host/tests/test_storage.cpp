// The files on the SD card (src/main/storage/): the lab's settings file and
// a recording file, written and read by the mod's own code against the
// card of host/card.h, and the recorded inputs' encoding
// (src/main/record/slots.cpp).
//
// The mod writes its structures as they lie in memory, which on the console
// is big-endian. Here they lie the PC's way round, so a file written by
// these tests is not a file the console could read, and the console's files
// are not read here: what is tested is the logic (what is kept, what is
// refused, what an older or damaged file does), not the byte order.
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <sr/sr_common.h>

#include "host/canvas.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/record/slots.h"
#include "main/cpu/lab_data.h"
#include "main/cpu/options.h"
#include "main/game/overlays.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/notice.h"
#include "main/storage/recording_file.h"
#include "main/storage/settings_file.h"
#include "main/storage/storage.h"
#include "main/ui/lab_menu.h"
#include "main/ui/osd_place.h"
#include "shared/game/menu_sound.h"
#include "main/ui/pages/cpu_rows.h"
#include "main/ui/settings_modal.h"
#include "menu/bests_file.h"
#include "menu/game/training_validate.h"
#include "menu/setup_browser.h"
#include "menu/quick_setup.h"
#include "menu/session.h"
#include "shared/drill_session.h"
#include "shared/game/pad_map.h"

using namespace tm;
using main::Settings;

namespace {
    const char kFileA[] = "settings-a.bin";
    const char kFileB[] = "settings-b.bin";

    // A boot: the stub's block is all zero, the match module resets its
    // settings and reads the card.
    u8* boot()
    {
        // Whatever an earlier test left in flight is finished first (the
        // mod's state outlives a test).
        storage::detach();
        host::log::clear();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);
        storage::attach(block);
        return block;
    }

    // Rendered frames: the storage is polled once in each.
    void frames(int count = 4)
    {
        for (int i = 0; i < count; i++)
        {
            storage::onRender(host::fakes::match());
        }
    }

    void closeMenu()
    {
        storage::settingsMenuClosed();
        frames();
    }

    storage::FileHeader* header(const char* name)
    {
        return reinterpret_cast<storage::FileHeader*>(host::card::data(name));
    }

    // After a file's bytes were changed on purpose: the checksum a writer
    // would have given it.
    void reseal(const char* name)
    {
        storage::FileHeader* h = header(name);
        h->checksum = storage::checksum(host::card::data(name) + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
    }

    storage::AreaEntry* areaEntry(const char* name, int id)
    {
        u8* file = host::card::data(name);
        storage::SettingsHead* head = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
        storage::AreaEntry* table =
            reinterpret_cast<storage::AreaEntry*>(file + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
        for (int i = 0; i < head->areaCount; i++)
        {
            if (table[i].id == id)
            {
                return &table[i];
            }
        }
        return NULL;
    }

    // Settings a player might choose, in fields the card keeps and in
    // fields it does not.
    void choose(Settings& s)
    {
        s.general.ledgeHud = 1;
        s.general.ledgeMaxFrames = 48;
        s.general.cameraMode = 1;
        s.general.moveStaling = 0;
        s.general.diDisplay = 1;
        s.general.playerInfiniteShields = cpu::kShieldsOn;
        s.controls.advanceButton = main::kAdvanceX;
        s.controls.advanceDelay = 12;
        s.controls.dpadDown = main::kDownFrameAdvance;
        s.display.hitboxes = 2;
        s.display.envCollision = 1;
        s.display.heatmap = 1;
        s.display.grabVisualizer = 1;
        s.display.inputViewer = 1;
        s.display.psaInspector = 1;
        s.info[0].size = main::kInfoLarge;
        s.info[1].rows[3] = 2;
        s.osd.wavedash = 0;
        s.osd.advantageTolerance = 3;
        s.osd.movementFx = main::kMovementFxBoth;
        s.recording.randomPercent[1] = 25;
        s.recording.respawnAutoDrop = 1;
        s.recording.savestateRng = main::kSavestateRngFresh;
        s.overlay[1].groups[4] = 1;
        s.techInvis.mode = main::kTechInvisCpu;
        s.techInvis.delay = 4;
        s.characterRng.peachTurnip = main::kTurnipStitchFace;
        s.characterRng.peachSmash = main::kSmashFryingPan;
        s.stageOptions.hazards = main::kStageHazardOff;
        s.stageOptions.ledgeGrabBox = 1;
        s.fighterMechanics.samusBeam = main::kBeamIce;
        s.fighterMechanics.mewtwoHover = main::kMechAlways;
        s.inputViewerOpts.threatRange = 1;
        s.inputViewerOpts.threatTrigger = 1;
        s.cpu.options.recovery = cpu::kRecoveryGame;
        s.cpu.options.shieldTiming = cpu::kShieldTimingFirstGap;
        s.cpu.options.ledgeOption = cpu::kLedgeRoll;
        s.cpu.options.clatterEscape = cpu::kMashHigh;
        s.cpu.options.adaptiveMode = cpu::kAdaptiveTrack;
        s.comboTrainer.enabled = 1;
        s.comboTrainer.resetTarget = main::kComboResetSavestate;
        s.comboTrainer.fixPosition = 1;
        s.comboTrainer.comboTimerAdjustment = -4;
        s.comboTrainer.fixedDamage = 35;
        s.comboTrainer.enabledMeters = main::kMeterHitstun | main::kMeterDi;
        // Kept for the session only.
        s.general.playerPercent = 123;
        s.general.lockPlayerPercent = 1;
        s.general.frameAdvance = 1;
        s.display.debugOverlay = 1;
        s.cpu.percent = 45;
        s.cpu.lockPercent = 1;
        s.recording.hmnSlot = 3;
        s.recording.loop = 1;
    }

    // What the next boot must hold after `chosen` was saved: the same,
    // with the session-only fields (settings_file.cpp lists them and says
    // why) back at the defaults.
    Settings afterReboot(const Settings& chosen, const Settings& defaults)
    {
        Settings e = chosen;
        e.general.playerPercent = defaults.general.playerPercent;
        e.general.lockPlayerPercent = defaults.general.lockPlayerPercent;
        e.general.frameAdvance = defaults.general.frameAdvance;
        e.general.ledgeHud = defaults.general.ledgeHud;
        e.general.cameraMode = defaults.general.cameraMode;
        e.general.gameSpeed = defaults.general.gameSpeed;
        e.general.moveStaling = defaults.general.moveStaling;
        e.general.playerInfiniteShields = defaults.general.playerInfiniteShields;
        e.display.debugOverlay = defaults.display.debugOverlay;
        e.display.hud = defaults.display.hud;
        e.display.hitboxes = defaults.display.hitboxes;
        e.display.models = defaults.display.models;
        e.display.envCollision = defaults.display.envCollision;
        e.display.stageModel = defaults.display.stageModel;
        e.display.effects = defaults.display.effects;
        e.display.heatmap = defaults.display.heatmap;
        e.display.heatmapBounds = defaults.display.heatmapBounds;
        e.display.heatmapOpacity = defaults.display.heatmapOpacity;
        e.display.heatmapColorFrames = defaults.display.heatmapColorFrames;
        e.display.grabVisualizer = defaults.display.grabVisualizer;
        e.display.psaInspector = defaults.display.psaInspector;
        memcpy(e.info, defaults.info, sizeof(e.info));
        e.cpu.percent = defaults.cpu.percent;
        e.cpu.lockPercent = defaults.cpu.lockPercent;
        e.cpu.options.control = defaults.cpu.options.control;
        e.cpu.options.intangible = defaults.cpu.options.intangible;
        e.cpu.options.controlledBy = defaults.cpu.options.controlledBy;
        e.comboTrainer.enabled = defaults.comboTrainer.enabled;
        e.comboTrainer.recoveryTrainer = defaults.comboTrainer.recoveryTrainer;
        u32 from = offsetof(main::RecordingSettings, randomPercent);
        u32 to = offsetof(main::RecordingSettings, respawnAutoDrop);
        memcpy(reinterpret_cast<u8*>(&e.recording) + from, reinterpret_cast<const u8*>(&defaults.recording) + from,
               to - from);
        e.techInvis = defaults.techInvis;
        e.characterRng = defaults.characterRng;
        e.stageOptions = defaults.stageOptions;
        e.fighterMechanics = defaults.fighterMechanics;
        e.inputViewerOpts.threatRange = defaults.inputViewerOpts.threatRange;
        e.inputViewerOpts.threatTrigger = defaults.inputViewerOpts.threatTrigger;
        e.fighterKits = defaults.fighterKits;
        return e;
    }

    void sameSettings(const char* file, int line, const Settings& expected, const Settings& found)
    {
        const u8* e = reinterpret_cast<const u8*>(&expected);
        const u8* f = reinterpret_cast<const u8*>(&found);
        for (u32 i = 0; i < sizeof(Settings); i++)
        {
            if (e[i] != f[i])
            {
                host::test::fail(file, line, "the settings differ at byte %lu of main::Settings: expected %d, found %d", i,
                                 e[i], f[i]);
                return;
            }
        }
    }
#define CHECK_SETTINGS(expected, found) sameSettings(__FILE__, __LINE__, (expected), (found))

    // Saves `chosen` over the defaults and leaves the card holding it.
    void saveChosen(Settings& defaults, Settings& chosen)
    {
        boot();
        defaults = main::settings();
        choose(main::settings());
        chosen = main::settings();
        closeMenu();
    }
}

// ---- the settings file ------------------------------------------------------

TEST(settings_file, a_first_boot_with_an_empty_card)
{
    u8* block = boot();
    CHECK_LOG("storage: settings files: a file not found (0), b file not found (0)");
    CHECK(!storage::noticeActive());
    const storage::State* state = storage::blockState(block);
    CHECK_EQ(storage::kStateMagic, state->magic);
    CHECK_EQ(0, state->sequence);

    // Closing the menu with nothing changed writes nothing.
    closeMenu();
    CHECK_EQ(0, host::card::writes());
    CHECK_EQ(0, host::card::fileCount());
    storage::detach();
}

TEST(settings_file, written_then_read_gives_the_same_settings)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    CHECK(host::card::folderMade());
    REQUIRE(host::card::has(kFileA));
    CHECK(!host::card::has(kFileB));
    CHECK_LOG("storage: settings saved to settings-a.bin (save 1,");

    const storage::FileHeader* h = header(kFileA);
    CHECK_EQ(storage::kSettingsMagic, h->magic);
    CHECK_EQ(storage::kSettingsFormat, h->format);
    CHECK_EQ(sizeof(storage::FileHeader), h->headerSize);
    CHECK_EQ(1, h->sequence);
    CHECK_EQ(storage::padded(h->size), host::card::size(kFileA));
    CHECK_EQ(storage::checksum(host::card::data(kFileA) + storage::kChecksumFrom, h->size - storage::kChecksumFrom),
             h->checksum);
    CHECK_EQ(storage::kOk, storage::checkHeader(host::card::data(kFileA), h->size, storage::kSettingsMagic,
                                                storage::kSettingsFormat, true));
    storage::detach();

    boot();
    CHECK_LOG("storage: settings loaded from settings-a.bin (save 1, layout 2): 22 areas, 0 with new fields, "
              "0 at defaults, 0 unknown");
    CHECK(!storage::noticeActive());
    CHECK_SETTINGS(afterReboot(chosen, defaults), main::settings());
    // What was loaded is what the card holds: closing the menu writes nothing.
    int writes = host::card::writes();
    closeMenu();
    CHECK_EQ(writes, host::card::writes());
    storage::detach();
}

// Each save goes to the other of the two files, so the last good one stays
// until the new one is complete; the higher save number wins at boot.
TEST(settings_file, saves_alternate_and_the_newest_is_loaded)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen); // save 1 to a
    main::settings().general.ledgeMaxFrames = 50;
    closeMenu(); // save 2 to b
    main::settings().general.ledgeMaxFrames = 60;
    closeMenu(); // save 3 to a
    REQUIRE(host::card::has(kFileA) && host::card::has(kFileB));
    CHECK_EQ(3, header(kFileA)->sequence);
    CHECK_EQ(2, header(kFileB)->sequence);
    storage::detach();

    boot();
    CHECK_LOG("storage: settings files: a done (3), b done (2)");
    CHECK_EQ(60, main::settings().general.ledgeMaxFrames);
    storage::detach();

    // The newest damaged: the other one is used, and nothing is said.
    host::card::data(kFileA)[80] ^= 0x40;
    boot();
    CHECK_LOG("storage: settings files: a the file is damaged (0), b done (2)");
    CHECK_LOG("storage: settings loaded from settings-b.bin (save 2,");
    CHECK_EQ(50, main::settings().general.ledgeMaxFrames);
    CHECK(!storage::noticeActive());
    // The next save replaces the damaged file, numbered after the good one.
    main::settings().general.ledgeMaxFrames = 40;
    closeMenu();
    CHECK_EQ(3, header(kFileA)->sequence);
    CHECK_EQ(storage::kOk, storage::checkHeader(host::card::data(kFileA), header(kFileA)->size, storage::kSettingsMagic,
                                                storage::kSettingsFormat, true));
    CHECK_EQ(2, header(kFileB)->sequence);
    storage::detach();
}

// Every way a lone file can be wrong: the defaults stay, the player is
// told, and no read is ever asked for bytes the file does not hold (the
// card fails the test if one is).
TEST(settings_file, a_damaged_file_is_refused)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u32 size = host::card::size(kFileA);
    u8 good[1024];
    REQUIRE(size <= sizeof(good));
    memcpy(good, host::card::data(kFileA), size);

    struct Damage {
        const char* what;
        int kind;
    };
    static const Damage kDamages[] = {
        {"a changed byte in an area", 0},  {"a changed byte in the header's checked part", 1},
        {"another magic", 2},              {"cut short on the card", 3},
        {"shorter than a header", 4},      {"a size past what a settings file can be", 5},
        {"a size below the header", 6},    {"an area table that points outside the file", 7},
        {"an older format", 8},            {"an area count past the table's limit", 9},
    };
    for (u32 i = 0; i < sizeof(kDamages) / sizeof(kDamages[0]); i++)
    {
        host::card::put(kFileA, good, size);
        storage::FileHeader* h = header(kFileA);
        u32 fileSize = h->size;
        switch (kDamages[i].kind)
        {
        case 0:
            host::card::data(kFileA)[fileSize - 5] ^= 0x01;
            break;
        case 1:
            host::card::data(kFileA)[20] ^= 0x80; // the header's reserved bytes are under the checksum
            break;
        case 2:
            h->magic = storage::kRecordingMagic;
            break;
        case 3:
            host::card::put(kFileA, good, fileSize - 40);
            break;
        case 4:
            host::card::put(kFileA, good, 10);
            break;
        case 5:
            h->size = 4000;
            break;
        case 6:
            h->size = 24;
            break;
        case 7:
            areaEntry(kFileA, storage::kAreaOsd)->offset = fileSize + 100;
            reseal(kFileA);
            break;
        case 8:
            h->format = 0;
            break;
        case 9:
            reinterpret_cast<storage::SettingsHead*>(host::card::data(kFileA) + sizeof(storage::FileHeader))->areaCount = 200;
            reseal(kFileA);
            break;
        }
        boot();
        if (!host::log::contains("storage: notice: Lab settings file damaged: defaults used"))
        {
            host::test::fail(__FILE__, __LINE__, "%s: expected the \"damaged: defaults used\" notice; the mod logged:\n%s",
                             kDamages[i].what, host::log::text());
        }
        const u8* e = reinterpret_cast<const u8*>(&defaults);
        if (memcmp(e, &main::settings(), sizeof(Settings)) != 0)
        {
            host::test::fail(__FILE__, __LINE__, "%s: the settings are not the defaults", kDamages[i].what);
        }
        storage::detach();
    }
    // Status == 1 read error where readSDFile already freed `buf`: no double-free.
    host::card::setReadStatus(1, 1, true);
    boot();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    storage::detach();
}

// A file of a newer format is left alone: not used, and while it is the
// newest file on the card no settings write happens for the session (neither
// replacing the newer file nor superseding it in the other slot).
TEST(settings_file, a_newer_format_is_not_used_and_not_overwritten)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u8 older[1024];
    u32 size = host::card::size(kFileA);
    header(kFileA)->sequence = 10;
    reseal(kFileA);
    memcpy(older, host::card::data(kFileA), size);

    // Lone newer-format file in slot A (valid checksum).
    header(kFileA)->format = storage::kSettingsFormat + 1;
    header(kFileA)->sequence = 9;
    reseal(kFileA);
    u8 newer[1024];
    memcpy(newer, host::card::data(kFileA), size);

    boot();
    CHECK_LOG("storage: settings files: a made by a newer version (9), b file not found (0)");
    CHECK_LOG("storage: notice: Lab settings are from a newer version: not used");
    CHECK_SETTINGS(defaults, main::settings());
    int writes = host::card::writes();
    host::log::clear();
    main::settings().general.diDisplay = 1;
    closeMenu();
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kFileB));
    CHECK(memcmp(newer, host::card::data(kFileA), size) == 0);
    CHECK_EQ(1, main::settings().general.diDisplay);
    CHECK(!host::log::contains("storage: notice: Lab settings are from a newer version"));
    // Even Reset Lab Settings must not write while a newer format is on the card.
    storage::settingsReset();
    closeMenu();
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kFileB));
    storage::detach();

    // Dual-slot downgrade: valid format-1 slot A (seq 10) + valid newer-format slot B (seq 11).
    host::card::put(kFileA, older, size);
    memcpy(newer, older, size);
    reinterpret_cast<storage::FileHeader*>(newer)->format = storage::kSettingsFormat + 1;
    reinterpret_cast<storage::FileHeader*>(newer)->sequence = 11;
    host::card::put(kFileB, newer, size);
    reseal(kFileB);
    memcpy(newer, host::card::data(kFileB), size);

    boot();
    CHECK_LOG("storage: notice: Lab settings are from a newer version: not used");
    CHECK_SETTINGS(defaults, main::settings());
    writes = host::card::writes();
    main::settings().general.diDisplay = 1;
    closeMenu();
    CHECK_EQ(writes, host::card::writes());
    CHECK(memcmp(older, host::card::data(kFileA), size) == 0);
    CHECK(memcmp(newer, host::card::data(kFileB), size) == 0);
    storage::detach();
}

// A single corrupted bit flipping format > current (with bad checksum) must be
// classified as kCorrupt, fall back to the healthy A/B slot, and keep saving enabled.
TEST(settings_file, corrupt_newer_format_falls_back_to_healthy_slot_and_keeps_saving)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u32 size = host::card::size(kFileA);
    u8 older[1024];
    header(kFileA)->sequence = 10;
    reseal(kFileA);
    memcpy(older, host::card::data(kFileA), size);

    // Slot B has format > current and higher sequence, but corrupted checksum (not resealed).
    u8 badNewer[1024];
    memcpy(badNewer, older, size);
    reinterpret_cast<storage::FileHeader*>(badNewer)->format = storage::kSettingsFormat + 2;
    reinterpret_cast<storage::FileHeader*>(badNewer)->sequence = 0xFFFFFFFEu;
    host::card::put(kFileB, badNewer, size);

    boot();
    CHECK_LOG("storage: settings files: a done (10), b the file is damaged (0)");
    CHECK(!host::log::contains("newer version"));
    CHECK_SETTINGS(afterReboot(chosen, defaults), main::settings());

    // Saving must still work and replace the damaged slot B with sequence 11.
    int writes = host::card::writes();
    main::settings().general.diDisplay = 0;
    closeMenu();
    CHECK_EQ(writes + 1, host::card::writes());
    CHECK_EQ(11u, header(kFileB)->sequence);
    CHECK_EQ(storage::kSettingsFormat, header(kFileB)->format);
    storage::detach();
}

// Upgrading from a pre-v2 (layout 1) SD card file cleanly adopts the fresh v2
// defaults, posts a calm informational toast, and rewrites layout 2 on the
// next menu close without requiring any manual change. A layout > kSettingsVersion
// file is refused without overwriting.
TEST(settings_file, layout_1_auto_upgrades_to_v2_defaults_and_newer_layout_is_refused)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();

    // Verify fresh v2 out-of-the-box defaults.
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));
    CHECK_EQ(static_cast<int>(main::kOsdPresetAllOff), static_cast<int>(defaults.osd.preset));
    CHECK_EQ(3, static_cast<int>(defaults.osd.maxMessages));
    CHECK_EQ(1, static_cast<int>(defaults.osd.suggestedOsds));
    CHECK_EQ(0, static_cast<int>(defaults.osd.wavedash));
    CHECK_EQ(0, static_cast<int>(defaults.osd.lCancel));
    CHECK_EQ(0, static_cast<int>(defaults.osd.ledgedashInfo));
    CHECK_EQ(0, static_cast<int>(defaults.osd.actOos));
    CHECK_EQ(0, static_cast<int>(defaults.osd.frameAdvantage));
    CHECK_EQ(0, static_cast<int>(defaults.osd.frameAdvantageOnHit));
    CHECK_EQ(static_cast<int>(main::kMovementFxOff), static_cast<int>(defaults.osd.movementFx));
    CHECK_EQ(static_cast<int>(cpu::kRecoveryPPlusAi), static_cast<int>(defaults.cpu.options.recovery));
    CHECK_EQ(static_cast<int>(cpu::kShieldTimingFullMove), static_cast<int>(defaults.cpu.options.shieldTiming));
    CHECK_EQ(1, static_cast<int>(defaults.cpu.options.counterGround));
    CHECK_EQ(4, static_cast<int>(defaults.cpu.options.counterAir));
    CHECK_EQ(1, static_cast<int>(defaults.cpu.options.counterShield));
    CHECK_EQ(0, static_cast<int>(defaults.general.ledgeHud));

    // Rewrite settings-a.bin as an older layout 1 file holding non-default chosen values.
    storage::SettingsHead* head =
        reinterpret_cast<storage::SettingsHead*>(host::card::data(kFileA) + sizeof(storage::FileHeader));
    CHECK_EQ(2, static_cast<int>(head->layout));
    head->layout = 1;
    reseal(kFileA);

    // Booting with a layout 1 save keeps defaults active and arms the v1 -> v2 upgrade modal.
    boot();
    CHECK(storage::settingsUpgradePending());
    CHECK_LOG("storage: settings layout 1 older than 2");
    CHECK_SETTINGS(defaults, main::settings());

    // Choosing Option 0 (Reset All Settings) resets all to v2 defaults and saves clean layout 2 immediately.
    int writesBefore = host::card::writes();
    storage::settingsUpgradeApply(storage::kUpgradeResetAll);
    frames();
    CHECK(!storage::settingsUpgradePending());
    CHECK(host::card::writes() > writesBefore);
    REQUIRE(host::card::has(kFileB));
    CHECK_EQ(2, static_cast<int>(header(kFileB)->sequence));
    storage::SettingsHead* headB =
        reinterpret_cast<storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    CHECK_EQ(2, static_cast<int>(headB->layout));
    storage::detach();

    // Next boot loads layout 2 cleanly with zero notice and no upgrade modal.
    boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK_LOG("storage: settings loaded from settings-b.bin (save 2, layout 2)");
    CHECK(!storage::noticeActive());
    CHECK_SETTINGS(defaults, main::settings());
    storage::detach();

    // Layout > kSettingsVersion (same format 1): refused cleanly and never overwritten.
    headB = reinterpret_cast<storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    headB->layout = main::kSettingsVersion + 1;
    reseal(kFileB);

    boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK_LOG("storage: notice: Lab settings are from a newer version: not used");
    CHECK_SETTINGS(defaults, main::settings());
    writesBefore = host::card::writes();
    main::settings().general.diDisplay = 1;
    closeMenu();
    CHECK_EQ(writesBefore, host::card::writes());
    storage::detach();
}

// Comprehensive v1 -> v2 Settings Update Modal test covering all 3 choices
// (Reset All, Reset Affected, Keep My Settings), obsolete area trimming,
// clamping/sanitization, wait-for-neutral input navigation, and 1-area osd_quick load.
TEST(settings_file, v1_to_v2_upgrade_modal_three_choices_and_input_flow)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();

    // Build a realistic v1 file (kMaxAreas == 16) from settings-a.bin with:
    //  - kAreaGeneral truncated (used changed -> affected)
    //  - kAreaComboTrainer generation set to legacy gen 1 (gen changed -> affected)
    //  - kAreaFighterMechanics replaced by an obsolete area id 60 (missing in v1 -> affected, id 60 trimmed)
    //  - kAreaDisplay untouched (same gen + used -> unaffected, with out-of-range hitboxes=99 to verify clamp)
    //  - kAreaControls & kAreaOsd untouched (same gen + used -> unaffected)
    u8 v1Raw[storage::kSettingsFileCap];
    memset(v1Raw, 0, sizeof(v1Raw));
    const u8* orig = host::card::data(kFileA);
    const storage::SettingsHead* origHead =
        reinterpret_cast<const storage::SettingsHead*>(orig + sizeof(storage::FileHeader));
    u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
    const storage::AreaEntry* origEntries = reinterpret_cast<const storage::AreaEntry*>(orig + tableOff);

    u16 newCount = origHead->areaCount; // 16 == kMaxAreas
    u32 at = tableOff + newCount * sizeof(storage::AreaEntry);
    storage::AreaEntry* dstEntries = reinterpret_cast<storage::AreaEntry*>(v1Raw + tableOff);
    for (u16 i = 0; i < origHead->areaCount; i++)
    {
        dstEntries[i] = origEntries[i];
        dstEntries[i].offset = at;
        if (dstEntries[i].id == storage::kAreaFighterMechanics)
        {
            // Obsolete v1 area id 60 (must be trimmed on all 3 upgrade choices).
            dstEntries[i].id = 60;
            dstEntries[i].generation = 1;
            dstEntries[i].used = 4;
            v1Raw[at] = 0xDE;
            v1Raw[at + 1] = 0xAD;
            at += 4;
            continue;
        }
        if (dstEntries[i].id == storage::kAreaGeneral)
        {
            dstEntries[i].used = offsetof(main::GeneralSettings, diDisplay); // grown/changed
        }
        else if (dstEntries[i].id == storage::kAreaComboTrainer)
        {
            dstEntries[i].generation = 1; // legacy gen 1
        }
        u32 room = (static_cast<u32>(dstEntries[i].used) + 3u) & ~3u;
        memcpy(v1Raw + at, orig + origEntries[i].offset, dstEntries[i].used);
        // Inject an out-of-range byte in Display (inputViewer = 99) to verify sanitization.
        if (dstEntries[i].id == storage::kAreaDisplay)
        {
            v1Raw[at + offsetof(main::DisplaySettings, inputViewer)] = 99;
        }
        at += room;
    }

    storage::FileHeader* v1h = reinterpret_cast<storage::FileHeader*>(v1Raw);
    storage::SettingsHead* v1head = reinterpret_cast<storage::SettingsHead*>(v1Raw + sizeof(storage::FileHeader));
    v1head->areaCount = newCount;
    v1head->layout = 1;
    v1h->magic = storage::kSettingsMagic;
    v1h->format = storage::kSettingsFormat;
    v1h->headerSize = sizeof(storage::FileHeader);
    v1h->size = at;
    v1h->sequence = 1;
    v1h->checksum = storage::checksum(v1Raw + storage::kChecksumFrom, at - storage::kChecksumFrom);

    // ---- Choice 1: Reset Affected Settings ----
    host::card::reset();
    host::card::put(kFileA, v1Raw, at);
    boot();
    CHECK(storage::settingsUpgradePending());
    CHECK_EQ(3, storage::settingsUpgradeAffectedCount()); // kAreaGeneral + kAreaComboTrainer + missing kAreaFighterMechanics

    // Exercise modal input: held A on first frame is ignored (wait-for-neutral), then Down + A picks Choice 1.
    ui::settingsModalAttach();
    CHECK(ui::settingsModalOpen());
    CHECK_EQ(0, ui::settingsModalCursor());
    ui::SettingsModalInput heldA = {game::kPadA, game::kPadA, 0, 0, static_cast<u32>(gfPadType::GCC)};
    CHECK(!ui::settingsModalStep(heldA));
    CHECK(ui::settingsModalOpen());
    ui::SettingsModalInput neutral = {0, 0, 0, 0, static_cast<u32>(gfPadType::GCC)};
    CHECK(!ui::settingsModalStep(neutral));
    ui::SettingsModalInput down = {game::kPadDDown, game::kPadDDown, 0, 0, static_cast<u32>(gfPadType::GCC)};
    CHECK(!ui::settingsModalStep(down));
    CHECK_EQ(1, ui::settingsModalCursor());
    CHECK(!ui::settingsModalStep(neutral));
    CHECK(ui::settingsModalStep(heldA));
    CHECK(!ui::settingsModalOpen());
    frames();

    // Affected areas (General, ComboTrainer) reset to v2 defaults; untouched areas (Controls, OSD) preserved!
    CHECK_EQ(static_cast<int>(defaults.general.ledgeMaxFrames),
             static_cast<int>(main::settings().general.ledgeMaxFrames));
    CHECK_EQ(static_cast<int>(defaults.comboTrainer.resetTarget),
             static_cast<int>(main::settings().comboTrainer.resetTarget));
    CHECK_EQ(static_cast<int>(chosen.controls.advanceButton),
             static_cast<int>(main::settings().controls.advanceButton));
    CHECK_EQ(static_cast<int>(chosen.osd.wavedash), static_cast<int>(main::settings().osd.wavedash));
    // Display had out-of-range inputViewer=99 -> clamped to max valid value (3)!
    CHECK_EQ(3, static_cast<int>(main::settings().display.inputViewer));
    // Clean v2 file written to slot B with obsolete area 60 trimmed (19 areas, not 20).
    REQUIRE(host::card::has(kFileB));
    storage::SettingsHead* savedHead =
        reinterpret_cast<storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    CHECK_EQ(2, static_cast<int>(savedHead->layout));
    CHECK_EQ(22, static_cast<int>(savedHead->areaCount));
    CHECK(areaEntry(kFileB, 60) == NULL);
    storage::detach();

    // ---- Choice 2: Keep My Settings ----
    host::card::reset();
    host::card::put(kFileA, v1Raw, at);
    boot();
    CHECK(storage::settingsUpgradePending());
    storage::settingsUpgradeApply(storage::kUpgradeKeepMine);
    frames();
    // Compatible prefix of kAreaGeneral (ledgeMaxFrames) preserved; new fields past old used at defaults;
    // gen-mismatched kAreaComboTrainer safely reset; out-of-range Display clamped; obsolete area 60 trimmed.
    CHECK_EQ(static_cast<int>(chosen.general.ledgeMaxFrames),
             static_cast<int>(main::settings().general.ledgeMaxFrames));
    CHECK_EQ(static_cast<int>(defaults.general.diDisplay), static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(static_cast<int>(defaults.comboTrainer.resetTarget),
             static_cast<int>(main::settings().comboTrainer.resetTarget));
    CHECK_EQ(static_cast<int>(chosen.controls.advanceButton),
             static_cast<int>(main::settings().controls.advanceButton));
    CHECK_EQ(3, static_cast<int>(main::settings().display.inputViewer));
    REQUIRE(host::card::has(kFileB));
    savedHead = reinterpret_cast<storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    CHECK_EQ(2, static_cast<int>(savedHead->layout));
    CHECK_EQ(22, static_cast<int>(savedHead->areaCount));
    CHECK(areaEntry(kFileB, 60) == NULL);
    storage::detach();

    // ---- Brand-new 1-area file created by Boot Menu Y: OSDs loads silently with zero modal/notice ----
    host::card::reset();
    main::OsdSettings quickOsd;
    menu::quickSetup::defaultOsdSettings(quickOsd);
    quickOsd.dashback = 1;
    quickOsd.maxMessages = 6;
    u8 oneArea[storage::kSettingsFileCap];
    u32 oneSize = 0;
    REQUIRE(menu::quickSetup::patchOsdAreaInFile(NULL, 0, quickOsd, oneArea, sizeof(oneArea), 1, oneSize));
    host::card::put(kFileA, oneArea, oneSize);
    boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(main::settings().osd.dashback));
    CHECK_EQ(6, static_cast<int>(main::settings().osd.maxMessages));
    storage::detach();
}

// A file written before a field was added to an area: the area's entry
// says how many bytes the writer knew. Those are taken, the rest keep this
// version's defaults, and the player is told.
TEST(settings_file, an_area_from_an_older_version_keeps_new_fields_at_their_defaults)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    // As if General had ended before DI Display and Player Infinite Shields,
    // and OSD before Item Throw.
    storage::AreaEntry* general = areaEntry(kFileA, storage::kAreaGeneral);
    storage::AreaEntry* osd = areaEntry(kFileA, storage::kAreaOsd);
    REQUIRE(general != NULL && osd != NULL);
    CHECK_EQ(sizeof(main::GeneralSettings), general->used);
    general->used = offsetof(main::GeneralSettings, diDisplay);
    osd->used = offsetof(main::OsdSettings, itemThrow);
    reseal(kFileA);

    boot();
    CHECK_LOG("22 areas, 2 with new fields, 0 at defaults, 0 unknown");
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    Settings expected = afterReboot(chosen, defaults);
    expected.general.diDisplay = defaults.general.diDisplay;
    expected.general.playerInfiniteShields = defaults.general.playerInfiniteShields;
    expected.osd.itemThrow = defaults.osd.itemThrow;
    expected.osd.movementFx = defaults.osd.movementFx;
    CHECK(chosen.general.diDisplay != defaults.general.diDisplay);
    CHECK_SETTINGS(expected, main::settings());
    storage::detach();
}

// An older settings file whose Controls area ends before allowCodeMenu reads 0
// (blocked default), and a saved 1 (allowed) round-trips through kAreaControls.
TEST(settings_file, a_controls_area_without_allow_code_menu_reads_blocked_default)
{
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    CHECK_EQ(0, static_cast<int>(defaults.controls.allowCodeMenu));
    main::settings().controls.allowCodeMenu = 1;
    closeMenu();
    storage::detach();

    const char* newest = header(kFileB)->sequence > header(kFileA)->sequence ? kFileB : kFileA;
    storage::AreaEntry* controls = areaEntry(newest, storage::kAreaControls);
    REQUIRE(controls != NULL);
    CHECK_EQ(sizeof(main::ControlSettings), controls->used);

    // Current file preserves allowCodeMenu = 1 across a reboot.
    boot();
    CHECK_EQ(1, static_cast<int>(main::settings().controls.allowCodeMenu));
    storage::detach();

    // Truncate kAreaControls to its pre-allowCodeMenu length (8 bytes): loads
    // as 0 (blocked default) while keeping the earlier Controls fields.
    controls = areaEntry(newest, storage::kAreaControls);
    REQUIRE(controls != NULL);
    controls->used = offsetof(main::ControlSettings, allowCodeMenu);
    reseal(newest);

    boot();
    CHECK_LOG("22 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(0, static_cast<int>(main::settings().controls.allowCodeMenu));
    CHECK_EQ(static_cast<int>(chosen.controls.advanceButton),
             static_cast<int>(main::settings().controls.advanceButton));
    storage::detach();
}

// An older settings file whose Controls area ends before menuStyle (9 bytes)
// migrates cleanly to 0 = Category Rail, while Top Tabs (1) round-trips cleanly.
TEST(settings_file, a_controls_area_without_menu_style_defaults_to_rail_c)
{
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));
    CHECK_EQ(16u, sizeof(main::ControlSettings));
    CHECK_EQ(744u, sizeof(main::Settings));
    CHECK_EQ(33u, offsetof(main::Settings, controls.menuStyle));

    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    CHECK_EQ(static_cast<int>(main::kMenuStyleRail), static_cast<int>(defaults.controls.menuStyle));
    main::settings().controls.allowCodeMenu = 1;
    main::settings().controls.menuStyle = main::kMenuStyleTabs;
    closeMenu();
    storage::detach();

    const char* newest = header(kFileB)->sequence > header(kFileA)->sequence ? kFileB : kFileA;
    storage::AreaEntry* controls = areaEntry(newest, storage::kAreaControls);
    REQUIRE(controls != NULL);
    CHECK_EQ(sizeof(main::ControlSettings), controls->used);
    CHECK_EQ(16u, controls->used);

    // Current file preserves menuStyle = Top Tabs across a reboot.
    boot();
    CHECK_EQ(static_cast<int>(main::kMenuStyleTabs), static_cast<int>(main::settings().controls.menuStyle));
    CHECK_EQ(1, static_cast<int>(main::settings().controls.allowCodeMenu));
    storage::detach();

    // Truncate kAreaControls to its pre-menuStyle length (9 bytes): loads
    // as Category Rail (0) while keeping allowCodeMenu = 1 and earlier fields.
    controls = areaEntry(newest, storage::kAreaControls);
    REQUIRE(controls != NULL);
    controls->used = offsetof(main::ControlSettings, menuStyle);
    CHECK_EQ(9u, controls->used);
    reseal(newest);

    boot();
    CHECK_LOG("22 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(static_cast<int>(main::kMenuStyleRail), static_cast<int>(main::settings().controls.menuStyle));
    CHECK_EQ(1, static_cast<int>(main::settings().controls.allowCodeMenu));
    CHECK_EQ(static_cast<int>(chosen.controls.advanceButton),
             static_cast<int>(main::settings().controls.advanceButton));
    storage::detach();
}

// Upgrading kAreaControls from 12 bytes (pre-drill-SFX) to 14 bytes is silent
// (no upgrade prompt), defaults Success to Coin (1) & Miss to Beep (1), and
// maps strictly to permanent Heap-0 Brawl SEs with 0.85f Clang & 11f Beep auto-stop.
TEST(settings_file, controls_area_drill_sfx_silent_upgrade_and_heap0_specs)
{
    int id = -1;
    float vol = 0.0f;
    int autoStop = -1;
    CHECK(!game::drillSuccessCueSpec(game::kDrillSfxSuccessOff, id, vol));
    CHECK(game::drillSuccessCueSpec(game::kDrillSfxSuccessConfirm, id, vol));
    CHECK_EQ(0x0013, id);
    CHECK(vol > 0.99f);
    CHECK(game::drillSuccessCueSpec(game::kDrillSfxSuccessChime, id, vol));
    CHECK_EQ(0x2051, id);
    CHECK(vol > 0.99f);
    CHECK(game::drillSuccessCueSpec(game::kDrillSfxSuccessClang, id, vol));
    CHECK_EQ(0x00D9, id);
    CHECK(vol > 0.84f && vol < 0.86f);
    CHECK(game::drillSuccessCueSpec(game::kDrillSfxSuccessSnap, id, vol));
    CHECK_EQ(0x0001, id);
    CHECK(vol > 0.99f);

    CHECK(!game::drillMissCueSpec(game::kDrillSfxMissOff, id, autoStop));
    CHECK(game::drillMissCueSpec(game::kDrillSfxMissBeep, id, autoStop));
    CHECK_EQ(0x0003, id);
    CHECK_EQ(11, autoStop);
    CHECK(game::drillMissCueSpec(game::kDrillSfxMissTick, id, autoStop));
    CHECK_EQ(0x204D, id);
    CHECK_EQ(0, autoStop);
    CHECK(game::drillMissCueSpec(game::kDrillSfxMissBuzz, id, autoStop));
    CHECK_EQ(0x1EF6, id);
    CHECK_EQ(0, autoStop);

    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    CHECK_EQ(static_cast<int>(game::kDrillSfxSuccessConfirm), static_cast<int>(defaults.controls.drillSuccessSound));
    CHECK_EQ(1, static_cast<int>(defaults.controls.drillSuccessSound));
    CHECK_EQ(static_cast<int>(game::kDrillSfxMissBeep), static_cast<int>(defaults.controls.drillMissSound));
    main::settings().controls.drillSuccessSound = game::kDrillSfxSuccessChime;
    main::settings().controls.drillMissSound = game::kDrillSfxMissBuzz;
    closeMenu();
    storage::detach();

    // Round-trip non-default choices across reboot.
    boot();
    CHECK_EQ(static_cast<int>(game::kDrillSfxSuccessChime),
             static_cast<int>(main::settings().controls.drillSuccessSound));
    CHECK_EQ(static_cast<int>(game::kDrillSfxMissBuzz), static_cast<int>(main::settings().controls.drillMissSound));
    storage::detach();

    // Truncate kAreaControls to 12 bytes (pre-drill-SFX): silent upgrade, defaults to Confirm + Beep.
    const char* newest = header(kFileB)->sequence > header(kFileA)->sequence ? kFileB : kFileA;
    storage::AreaEntry* controls = areaEntry(newest, storage::kAreaControls);
    REQUIRE(controls != NULL);
    controls->used = offsetof(main::ControlSettings, drillSuccessSound);
    CHECK_EQ(12u, controls->used);
    reseal(newest);

    boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK_EQ(static_cast<int>(game::kDrillSfxSuccessConfirm),
             static_cast<int>(main::settings().controls.drillSuccessSound));
    CHECK_EQ(static_cast<int>(game::kDrillSfxMissBeep), static_cast<int>(main::settings().controls.drillMissSound));
    storage::detach();
}

// playerInfiniteShields is session-only (always boots at On Until Hit = 1),
// including when loading older General areas truncated before it.
TEST(settings_file, general_area_without_player_infinite_shields_defaults_to_until_hit)
{
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));
    CHECK_EQ(16u, sizeof(main::GeneralSettings));
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    CHECK_EQ(static_cast<int>(cpu::kShieldsUntilHit), static_cast<int>(defaults.general.playerInfiniteShields));

    // Changing playerInfiniteShields to On (2) stays in RAM for the session,
    // writes 0 in the SD file, and boots back to Until Hit (1).
    main::settings().general.playerInfiniteShields = cpu::kShieldsOn;
    main::settings().general.ledgeMaxFrames = 52;
    closeMenu();
    storage::detach();
    boot();
    CHECK_EQ(static_cast<int>(cpu::kShieldsUntilHit), static_cast<int>(main::settings().general.playerInfiniteShields));
    storage::detach();

    // Truncate kAreaGeneral.used to before playerInfiniteShields (12 bytes):
    // loading must preserve the default Until Hit (1).
    const char* newest = header(kFileB)->sequence > header(kFileA)->sequence ? kFileB : kFileA;
    storage::AreaEntry* area = areaEntry(newest, storage::kAreaGeneral);
    REQUIRE(area != NULL);
    CHECK_EQ(sizeof(main::GeneralSettings), area->used);
    area->used = offsetof(main::GeneralSettings, playerInfiniteShields);
    CHECK_EQ(12u, area->used);
    reseal(newest);

    boot();
    CHECK_LOG("22 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(static_cast<int>(cpu::kShieldsUntilHit),
             static_cast<int>(main::settings().general.playerInfiniteShields));
    storage::detach();
}

// Existing v2 saves with kAreaGeneral.used == 15 (before comboCounter) upgrade
// silently without warning notices, keeping comboCounter at its default 0 and
// preserving earlier General fields; older truncated General areas still warn.
TEST(settings_file, general_area_15_bytes_upgrades_silently_with_combo_counter_default)
{
    CHECK_EQ(2, static_cast<int>(main::kSettingsVersion));
    CHECK_EQ(16u, sizeof(main::GeneralSettings));
    CHECK_EQ(744u, sizeof(main::Settings));
    CHECK_EQ(23u, offsetof(main::Settings, general.comboCounter));

    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    CHECK_EQ(0, static_cast<int>(defaults.general.comboCounter));
    main::settings().general.playerInfiniteShields = cpu::kShieldsOn;
    main::settings().general.frameMeter = main::kFrameMeterCpu;
    main::settings().general.comboCounter = 1;
    closeMenu();
    storage::detach();

    const char* newest = header(kFileB)->sequence > header(kFileA)->sequence ? kFileB : kFileA;
    storage::AreaEntry* area = areaEntry(newest, storage::kAreaGeneral);
    REQUIRE(area != NULL);
    CHECK_EQ(16u, area->used);

    // 1. Current 16-byte General area round-trips comboCounter = 1 and clamps out-of-range values.
    boot();
    CHECK_EQ(1, static_cast<int>(main::settings().general.comboCounter));
    main::settings().general.comboCounter = 7;
    main::sanitizeSettings(main::settings());
    CHECK_EQ(static_cast<int>(main::kComboCounterModeCount - 1), static_cast<int>(main::settings().general.comboCounter));
    storage::detach();

    // 2. Truncate kAreaGeneral.used to 15 (pre-comboCounter): upgrades silently (no notice, force = 1).
    area = areaEntry(newest, storage::kAreaGeneral);
    REQUIRE(area != NULL);
    area->used = offsetof(main::GeneralSettings, comboCounter);
    CHECK_EQ(15u, area->used);
    reseal(newest);

    storage::noticeClear();
    u8* blk = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(blk)->force));
    CHECK_LOG("22 areas, 1 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(0, static_cast<int>(main::settings().general.comboCounter));
    CHECK_EQ(static_cast<int>(chosen.general.ledgeMaxFrames),
             static_cast<int>(main::settings().general.ledgeMaxFrames));
    CHECK_EQ(static_cast<int>(chosen.general.diDisplay), static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(static_cast<int>(cpu::kShieldsUntilHit), static_cast<int>(main::settings().general.playerInfiniteShields));
    CHECK_EQ(static_cast<int>(main::kFrameMeterOn), static_cast<int>(main::settings().general.frameMeter));
    storage::detach();

    // 3. Combined silent growth (kAreaGeneral.used == 15 + kAreaOsd.used == 30) also upgrades silently.
    storage::AreaEntry* osdArea = areaEntry(newest, storage::kAreaOsd);
    REQUIRE(osdArea != NULL);
    osdArea->used = offsetof(main::OsdSettings, colorblindMode);
    reseal(newest);

    storage::noticeClear();
    blk = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(blk)->force));
    CHECK_LOG("22 areas, 2 with new fields, 0 at defaults, 0 unknown");
    CHECK_EQ(0, static_cast<int>(main::settings().general.comboCounter));
    CHECK_EQ(static_cast<int>(main::kColorblindOff), static_cast<int>(main::settings().osd.colorblindMode));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    storage::detach();

    // 4. Quick Setup partial save with kAreaGeneral.used == 15 also boots silently.
    host::card::reset();
    menu::quickSetup::QuickSetupData qd;
    menu::quickSetup::defaultQuickSetupData(qd);
    qd.general.frameMeter = main::kFrameMeterOn;
    qd.general.comboCounter = 1;
    u8 qfile[storage::kSettingsFileCap];
    u32 qsz = 0;
    REQUIRE(menu::quickSetup::patchQuickSetupAreasInFile(NULL, 0, qd, qfile, sizeof(qfile), 3, qsz));
    {
        storage::SettingsHead* qhd = reinterpret_cast<storage::SettingsHead*>(qfile + sizeof(storage::FileHeader));
        storage::AreaEntry* qtbl =
            reinterpret_cast<storage::AreaEntry*>(qfile + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
        for (u16 k = 0; k < qhd->areaCount; k++)
        {
            if (qtbl[k].id == storage::kAreaGeneral)
            {
                qtbl[k].used = offsetof(main::GeneralSettings, comboCounter);
            }
        }
        storage::FileHeader* qh = reinterpret_cast<storage::FileHeader*>(qfile);
        qh->checksum = storage::checksum(qfile + storage::kChecksumFrom, qh->size - storage::kChecksumFrom);
        host::card::put(kFileA, qfile, qsz);
    }
    storage::noticeClear();
    blk = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(blk)->force));
    CHECK_EQ(0, static_cast<int>(main::settings().general.comboCounter));
    CHECK_EQ(static_cast<int>(main::kFrameMeterOn), static_cast<int>(main::settings().general.frameMeter));
    storage::detach();

    // 5. Negative control: older truncated General area (used == 13) still emits the warning notice.
    host::card::reset();
    saveChosen(defaults, chosen);
    storage::detach();
    area = areaEntry(kFileA, storage::kAreaGeneral);
    REQUIRE(area != NULL);
    area->used = offsetof(main::GeneralSettings, offlineVersus);
    CHECK_EQ(13u, area->used);
    reseal(kFileA);

    storage::noticeClear();
    boot();
    CHECK(storage::noticeActive());
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    storage::detach();
}

TEST(settings_file, areas_of_another_generation_or_unknown_or_longer)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    // Tech Invisibility's fields changed meaning; Controls became an area
    // this version does not know; OSD comes from a version with two more
    // bytes of fields.
    areaEntry(kFileA, storage::kAreaTechInvis)->generation = 2;
    areaEntry(kFileA, storage::kAreaOsd)->used += 2;
    areaEntry(kFileA, storage::kAreaControls)->id = 60;
    reseal(kFileA);

    boot();
    CHECK_LOG("20 areas, 0 with new fields, 2 at defaults, 1 unknown");
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    Settings expected = afterReboot(chosen, defaults);
    expected.techInvis = defaults.techInvis;
    expected.controls = defaults.controls;
    CHECK_SETTINGS(expected, main::settings());
    storage::detach();
}

// An area whose generation differs from this version's reads at defaults.
TEST(settings_file, character_rng_of_another_generation_reads_as_default)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    storage::AreaEntry* rng = areaEntry(kFileA, storage::kAreaCharacterRng);
    REQUIRE(rng != NULL);
    CHECK_EQ(1, rng->generation);
    rng->generation = 2;
    reseal(kFileA);

    boot();
    CHECK_LOG("21 areas, 0 with new fields, 1 at defaults, 0 unknown");
    Settings expected = afterReboot(chosen, defaults);
    expected.characterRng = defaults.characterRng;
    CHECK(chosen.characterRng.peachTurnip != defaults.characterRng.peachTurnip);
    CHECK_EQ(main::kTurnipDefault, main::settings().characterRng.peachTurnip);
    CHECK_EQ(main::kSmashDefault, main::settings().characterRng.peachSmash);
    CHECK_SETTINGS(expected, main::settings());
    storage::detach();
}

// Values no menu row allows (a file edited by hand, or damaged in a way
// the checksum was made to agree with) are brought into range on load.
TEST(settings_file, values_out_of_range_are_clamped_on_load)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u8* file = host::card::data(kFileA);
    u32 from = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead) + storage::kAreaLast * sizeof(storage::AreaEntry);
    for (u32 i = from; i < header(kFileA)->size; i++)
    {
        file[i] = 0xEE;
    }
    reseal(kFileA);

    boot();
    CHECK_LOG("storage: settings loaded from settings-a.bin");
    const ui::MenuDef& menu = ui::labMenu();
    int checked = 0;
    for (int p = 0; p < menu.pageCount; p++)
    {
        const ui::Page& page = *menu.pages[p];
        for (int i = 0; i < page.count; i++)
        {
            const ui::Option& o = page.options[i];
            if (!ui::hasValue(o) || (o.flags & (ui::kFlagUnavailable | ui::kFlagScratch)) != 0)
            {
                continue;
            }
            int v = ui::optionValue(menu, o);
            int lo = o.kind == ui::kKindInt ? o.min : 0;
            int hi = o.kind == ui::kKindToggle ? 1 : o.max;
            if (v < lo || v > hi)
            {
                host::test::fail(__FILE__, __LINE__, "page \"%s\" row \"%s\": value %d is outside %d..%d", page.title,
                                 o.name != NULL ? o.name : "?", v, lo, hi);
            }
            checked++;
        }
    }
    CHECK(checked > 100);
    NOTE("%d menu values checked", checked);
    storage::detach();
}

// Fields that are not bound directly to a visible lab-menu row (cpuTables,
// overlay Jumps) must also be brought into range on load.
TEST(settings_file, fields_outside_menu_rows_are_sanitized_on_load)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u8* file = host::card::data(kFileA);
    u32 from = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead) + storage::kAreaLast * sizeof(storage::AreaEntry);
    for (u32 i = from; i < header(kFileA)->size; i++)
    {
        file[i] = 0xFF;
    }
    reseal(kFileA);

    boot();
    CHECK_LOG("storage: settings loaded from settings-a.bin");
    const Settings& s = main::settings();
    CHECK(s.cpuTables.ready <= 1);
    for (int i = 0; i < cpu::kAdvancedHits; i++)
    {
        const cpu::AdvancedHit& h = s.cpuTables.hits[i];
        CHECK(h.logic <= cpu::kLogicCustom);
        CHECK(h.action[0] < ui::pages::kCounterGroundSize);
        CHECK(h.action[1] < ui::pages::kCounterAirSize);
        CHECK(h.action[2] < ui::pages::kCounterShieldSize);
        for (int k = 0; k < 3; k++)
        {
            CHECK(h.delay[k] <= 99);
        }
    }
    for (int side = 0; side < main::kSideCount; side++)
    {
        CHECK(s.overlay[side].groups[game::kGroupJumps] < game::kOverlayChoiceCount);
    }
    CHECK_EQ(static_cast<int>(main::kMeterAll), static_cast<int>(s.comboTrainer.enabledMeters));
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, s.drillOsds.slots[i].addedMask);
        CHECK_EQ(0x3FFFFFu, s.drillOsds.slots[i].mutedMask);
    }
    storage::detach();
}

TEST(settings_file, combo_meters_corrupt_bit7_is_masked_on_load_and_round_trips)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();

    const u8 subset = main::kMeterHitlag | main::kMeterDi | main::kMeterIntang;
    storage::AreaEntry* comboArea = areaEntry(kFileA, storage::kAreaComboTrainer);
    REQUIRE(comboArea != NULL);
    u8* metersByte = host::card::data(kFileA) + comboArea->offset
                     + offsetof(main::ComboTrainerSettings, enabledMeters);

    // Corrupt bit 7 is masked off cleanly (kMeterAll == 0x7F) alongside sibling meter bits.
    *metersByte = static_cast<u8>(0x80u | subset);
    reseal(kFileA);
    boot();
    CHECK_EQ(static_cast<int>(subset), static_cast<int>(main::settings().comboTrainer.enabledMeters));
    storage::detach();

    // Only corrupt bit 7 set: loads cleanly as 0.
    *metersByte = 0x80u;
    reseal(kFileA);
    boot();
    CHECK_EQ(0, static_cast<int>(main::settings().comboTrainer.enabledMeters));

    // Round-trip a clean mask + StudyDisplayMode fields across save and reboot.
    const u8 nextMask = main::kMeterHitstun | main::kMeterLedgeIntang;
    main::settings().comboTrainer.enabledMeters = nextMask;
    main::settings().comboTrainer.meterNumbers = main::kStudyFrameAdv;
    main::settings().inputViewerOpts.moveFrameData = main::kStudyFrameAdv;
    main::settings().inputViewerOpts.hitboxArrows = main::kStudyAlways;
    closeMenu();
    storage::detach();
    boot();
    CHECK_EQ(static_cast<int>(nextMask), static_cast<int>(main::settings().comboTrainer.enabledMeters));
    CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(main::settings().comboTrainer.meterNumbers));
    CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(main::settings().inputViewerOpts.moveFrameData));
    CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));

    // Corrupt bit 7 is also masked through loadSettings().
    u8* block = host::fakes::block();
    main::settings().comboTrainer.enabledMeters = static_cast<u8>(0x80u | main::kMeterShieldstun);
    CHECK(!main::loadSettings(block));
    CHECK_EQ(static_cast<int>(main::kMeterShieldstun),
             static_cast<int>(main::settings().comboTrainer.enabledMeters));
    storage::detach();
}

// Pre-generation-3 SD saves used legacy noclip/resetP1 layout (gen 1 and gen 2).
// Bumping kAreaComboTrainer to generation 3 resets legacy gen-1 and gen-2 blobs
// to safe defaults (enabledMeters == 0, resetTarget == P1 + CPU,
// fixedDamageMode == 0) while preserving all other areas.
TEST(settings_file, combo_trainer_gen1_legacy_save_resets_to_safe_defaults)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();

    storage::AreaEntry* comboArea = areaEntry(kFileA, storage::kAreaComboTrainer);
    REQUIRE(comboArea != NULL);
    CHECK_EQ(3, comboArea->generation);
    for (u8 oldGen = 1; oldGen <= 2; oldGen++)
    {
        comboArea = areaEntry(kFileA, storage::kAreaComboTrainer);
        REQUIRE(comboArea != NULL);
        comboArea->generation = oldGen;
        comboArea->used = offsetof(main::ComboTrainerSettings, fixedDamageMode);
        u8* comboBytes = host::card::data(kFileA) + comboArea->offset;
        comboBytes[offsetof(main::ComboTrainerSettings, resetTarget)] = main::kComboResetSavestate;
        comboBytes[offsetof(main::ComboTrainerSettings, enabledMeters)] = main::kMeterAll;
        reseal(kFileA);

        boot();
        CHECK_LOG("21 areas, 0 with new fields, 1 at defaults, 0 unknown");
        CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
        CHECK_EQ(0, static_cast<int>(main::settings().comboTrainer.enabledMeters));
        CHECK_EQ(static_cast<int>(main::kComboResetBoth), static_cast<int>(main::settings().comboTrainer.resetTarget));
        CHECK_EQ(static_cast<int>(main::kComboDmgCpu), static_cast<int>(main::settings().comboTrainer.fixedDamageMode));
        Settings expected = afterReboot(chosen, defaults);
        expected.comboTrainer = defaults.comboTrainer;
        CHECK_SETTINGS(expected, main::settings());
        storage::detach();
    }
}

// Pre-generation-2 SD saves stored legacy Air/Shield counter indices and pool
// bitmasks from before the 5 dead DROPPED slots were removed. Bumping both
// kAreaCpu and kAreaCpuTables to generation 2 cleanly resets stale gen-1 blobs
// to fresh defaults while preserving all other 16 areas.
TEST(settings_file, cpu_and_cpu_tables_gen1_legacy_save_resets_stale_counters_and_pools)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();

    storage::AreaEntry* cpuArea = areaEntry(kFileA, storage::kAreaCpu);
    storage::AreaEntry* tblArea = areaEntry(kFileA, storage::kAreaCpuTables);
    REQUIRE(cpuArea != NULL && tblArea != NULL);
    CHECK_EQ(2, cpuArea->generation);
    CHECK_EQ(2, tblArea->generation);

    cpuArea->generation = 1;
    tblArea->generation = 1;
    u8* cpuBytes = host::card::data(kFileA) + cpuArea->offset;
    cpuBytes[offsetof(main::CpuSettings, options.counterAir)] = 34;    // stale pre-cleanup Air index
    cpuBytes[offsetof(main::CpuSettings, options.counterShield)] = 49; // stale pre-cleanup Shield index
    u8* tblBytes = host::card::data(kFileA) + tblArea->offset;
    memset(tblBytes + offsetof(cpu::CpuTables, poolBits), 0xFF, sizeof(chosen.cpuTables.poolBits));
    reseal(kFileA);

    boot();
    CHECK_LOG("20 areas, 0 with new fields, 2 at defaults, 0 unknown");
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    CHECK_EQ(static_cast<int>(defaults.cpu.options.counterGround),
             static_cast<int>(main::settings().cpu.options.counterGround));
    CHECK_EQ(static_cast<int>(defaults.cpu.options.counterAir),
             static_cast<int>(main::settings().cpu.options.counterAir));
    CHECK_EQ(static_cast<int>(defaults.cpu.options.counterShield),
             static_cast<int>(main::settings().cpu.options.counterShield));
    CHECK(memcmp(&defaults.cpuTables, &main::settings().cpuTables, sizeof(cpu::CpuTables)) == 0);
    Settings expected = afterReboot(chosen, defaults);
    expected.cpu = defaults.cpu;
    expected.cpuTables = defaults.cpuTables;
    CHECK_SETTINGS(expected, main::settings());
    storage::detach();
}

// Existing 16-area and 17-area v2 saves (pre-Area 17 kAreaOsdPresets and
// pre-Area 18 kAreaDrillOsds) stay 100% backwards-compatible: they load
// silently without triggering the v1 upgrade modal or notice, preserve all
// existing areas, and initialize missing new areas cleanly to zeroes.
TEST(settings_file, v2_16_area_save_backwards_compatible_with_area17)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();

    u8 raw[storage::kSettingsFileCap];
    memset(raw, 0, sizeof(raw));
    u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
    u16 count = 0;
    const u32 kPre17Mask = 0x1FFFEu; // ids 1..16 only
    u32 body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                   reinterpret_cast<const u8*>(&chosen), kPre17Mask, count);
    REQUIRE(body > 0 && count == 16);
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
    storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
    sh->areaCount = count;
    sh->layout = main::kSettingsVersion;
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = tableOff + body;
    fh->sequence = 9;
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    u8* block = boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(block)->force));
    CHECK_LOG("16 areas, 0 with new fields, 6 at defaults, 0 unknown");
    Settings expected = afterReboot(chosen, defaults);
    expected.osdPresets = defaults.osdPresets;
    expected.drillOsds = defaults.drillOsds;
    expected.inputViewerOpts = defaults.inputViewerOpts;
    expected.fighterKits = defaults.fighterKits;
    expected.inputHistory = defaults.inputHistory;
    CHECK_SETTINGS(expected, main::settings());
    CHECK_EQ(0u, main::settings().osdPresets.customMask[0]);
    CHECK_EQ(0u, main::settings().osdPresets.customMask[1]);
    CHECK_EQ(0u, main::settings().osdPresets.customMask[2]);
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].mutedMask);
    }
    // Resaving writes clean 22-area v2 blob.
    main::settings().osdPresets.customMask[0] = main::kOsdCustomSavedBit | 0x3Fu;
    closeMenu();
    REQUIRE(host::card::has(kFileB));
    const storage::SettingsHead* saved =
        reinterpret_cast<const storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    CHECK_EQ(22, static_cast<int>(saved->areaCount));
    storage::detach();

    // Existing 17-area v2 save (ids 1..17, missing Areas 18..20) also upgrades silently.
    chosen.osdPresets.customMask[0] = main::kOsdCustomSavedBit | 0x83B47u;
    memset(raw, 0, sizeof(raw));
    count = 0;
    const u32 kPre18Mask = 0x3FFFEu; // ids 1..17 only
    body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                               reinterpret_cast<const u8*>(&chosen), kPre18Mask, count);
    REQUIRE(body > 0 && count == 17);
    sh->areaCount = count;
    sh->layout = main::kSettingsVersion;
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = tableOff + body;
    fh->sequence = 12;
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    block = boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(block)->force));
    CHECK_LOG("17 areas, 0 with new fields, 5 at defaults, 0 unknown");
    CHECK_EQ(main::kOsdCustomSavedBit | 0x83B47u, main::settings().osdPresets.customMask[0]);
    for (int i = 0; i < main::kDrillOsdSlotCount; i++)
    {
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].addedMask);
        CHECK_EQ(0u, main::settings().drillOsds.slots[i].mutedMask);
    }
    closeMenu();
    REQUIRE(host::card::has(kFileB));
    saved = reinterpret_cast<const storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    CHECK_EQ(22, static_cast<int>(saved->areaCount));
    storage::detach();

    // Existing 18-area v2 save (ids 1..18, missing Areas 19..20) also upgrades silently.
    memset(raw, 0, sizeof(raw));
    count = 0;
    const u32 kPre19Mask = 0x7FFFEu; // ids 1..18 only
    body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                               reinterpret_cast<const u8*>(&chosen), kPre19Mask, count);
    REQUIRE(body > 0 && count == 18);
    sh->areaCount = count;
    sh->layout = main::kSettingsVersion;
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = tableOff + body;
    fh->sequence = 15;
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    block = boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(block)->force));
    CHECK_LOG("18 areas, 0 with new fields, 4 at defaults, 0 unknown");
    CHECK_EQ(0u, static_cast<u32>(main::settings().inputViewerOpts.mode));
    CHECK_EQ(1u, static_cast<u32>(main::settings().inputViewerOpts.labels));
    closeMenu();
    REQUIRE(host::card::has(kFileB));
    saved = reinterpret_cast<const storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    CHECK_EQ(22, static_cast<int>(saved->areaCount));
    storage::detach();

    // Existing 21-area v2 save (ids 1..21, missing Area 22 Input History) upgrades silently.
    memset(raw, 0, sizeof(raw));
    count = 0;
    const u32 kPre22Mask = 0x3FFFFEu; // ids 1..21 only
    body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                               reinterpret_cast<const u8*>(&chosen), kPre22Mask, count);
    REQUIRE(body > 0 && count == 21);
    sh->areaCount = count;
    sh->layout = main::kSettingsVersion;
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = tableOff + body;
    fh->sequence = 18;
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    block = boot();
    CHECK(!storage::settingsUpgradePending());
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(block)->force));
    CHECK_LOG("21 areas, 0 with new fields, 1 at defaults, 0 unknown");
    CHECK_EQ(static_cast<u32>(main::kInputHistOff), static_cast<u32>(main::settings().inputHistory.mode));
    CHECK_EQ(1u, static_cast<u32>(main::settings().inputHistory.bg));
    closeMenu();
    REQUIRE(host::card::has(kFileB));
    saved = reinterpret_cast<const storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader));
    CHECK_EQ(22, static_cast<int>(saved->areaCount));
    storage::detach();
}

// Partial files carrying 1..3 areas strictly within {General, Display, OSD}
// are treated as clean Quick Setup files (sets force=1, zero older-version notice),
// whereas partial files including other areas (e.g. CPU) trigger the notice.
TEST(settings_file, quick_setup_partial_file_1_to_3_areas_only)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();

    u8 raw[storage::kSettingsFileCap];
    memset(raw, 0, sizeof(raw));
    u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
    u16 count = 0;
    const u32 kQuickMask = storage::areaBit(storage::kAreaGeneral) | storage::areaBit(storage::kAreaDisplay)
                           | storage::areaBit(storage::kAreaOsd);
    u32 body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                   reinterpret_cast<const u8*>(&chosen), kQuickMask, count);
    REQUIRE(body > 0 && count == 3);
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
    storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
    sh->areaCount = count;
    sh->layout = main::kSettingsVersion;
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = tableOff + body;
    fh->sequence = 1;
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    u8* block = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(block)->force));
    CHECK_EQ(static_cast<int>(chosen.display.inputViewer), static_cast<int>(main::settings().display.inputViewer));
    CHECK_EQ(0, static_cast<int>(main::settings().display.hitboxes));
    CHECK_EQ(static_cast<int>(chosen.osd.wavedash), static_cast<int>(main::settings().osd.wavedash));
    storage::detach();

    // Partial save with non-Quick-Setup area (kAreaCpu) still surfaces notice.
    memset(raw, 0, sizeof(raw));
    count = 0;
    const u32 kMixedMask = storage::areaBit(storage::kAreaOsd) | storage::areaBit(storage::kAreaCpu);
    body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                               reinterpret_cast<const u8*>(&chosen), kMixedMask, count);
    REQUIRE(body > 0 && count == 2);
    sh->areaCount = count;
    sh->layout = main::kSettingsVersion;
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = tableOff + body;
    fh->sequence = 1;
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    boot();
    CHECK_LOG("storage: notice: Lab settings from an older version: new ones at defaults");
    storage::detach();
}

TEST(settings_file, a_locked_or_full_card)
{
    boot();
    main::settings().general.diDisplay = 1;
    host::card::setLocked(true);
    closeMenu();
    CHECK_LOG("storage: notice: Lab settings not saved: the file could not be written");
    CHECK_EQ(0, host::card::fileCount());

    // Unlocked: the change is still to be saved.
    host::card::setLocked(false);
    closeMenu();
    REQUIRE(host::card::has(kFileA));
    CHECK_EQ(1, header(kFileA)->sequence);

    // No room for the second save: half a file lands in b, and the player
    // is told.
    main::settings().general.ledgeMaxFrames = 40;
    host::card::setFull(true);
    host::log::clear();
    closeMenu();
    CHECK_LOG("storage: notice: Lab settings not saved: the SD card is full");
    REQUIRE(host::card::has(kFileB));
    storage::detach();

    // The next boot refuses the half file and loads the whole one.
    host::card::setFull(false);
    boot();
    CHECK_LOG("storage: settings files: a done (1), b the file is damaged (0)");
    CHECK_EQ(1, main::settings().general.diDisplay);
    CHECK(main::settings().general.ledgeMaxFrames != 40);
    storage::detach();
}

TEST(settings_file, a_slow_card_and_a_second_close_while_writing)
{
    boot();
    host::card::setDelay(3);
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed();
    frames(2);
    CHECK_EQ(0, host::card::fileCount()); // the folder request is still running
    // Changed and closed again before the first save is done.
    main::settings().general.ledgeMaxFrames = 40;
    storage::settingsMenuClosed();
    frames(40);
    REQUIRE(host::card::has(kFileA) && host::card::has(kFileB));
    CHECK_EQ(1, header(kFileA)->sequence);
    CHECK_EQ(2, header(kFileB)->sequence);
    storage::detach();

    host::card::setDelay(0);
    boot();
    CHECK_EQ(40, main::settings().general.ledgeMaxFrames);
    storage::detach();
}

// The module is unloaded while a save is in flight: detach finishes it.
TEST(settings_file, detach_finishes_a_save)
{
    boot();
    host::card::setDelay(5);
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed();
    frames(1);
    storage::detach();
    CHECK_LOG("storage: settings write finished at detach: done");
    REQUIRE(host::card::has(kFileA));
    CHECK_EQ(storage::kOk, storage::checkHeader(host::card::data(kFileA), header(kFileA)->size, storage::kSettingsMagic,
                                                storage::kSettingsFormat, true));
}

TEST(settings_file, reset_lab_settings_is_saved_even_when_nothing_differs)
{
    boot();
    storage::settingsReset();
    closeMenu();
    CHECK(host::card::has(kFileA));
    storage::detach();
}

TEST(settings_file, osd_position_defaults_to_sides_and_keeps_existing_file)
{
    boot();
    CHECK_EQ(osd::kPositionSides, main::settings().osd.position);
    main::settings().osd.position = osd::kPositionHud;
    closeMenu();
    REQUIRE(host::card::has(kFileA));
    storage::detach();

    // An existing settings file keeps the player's stored HUD choice.
    boot();
    CHECK_EQ(osd::kPositionHud, main::settings().osd.position);
    // Reset All Settings restores Sides.
    main::resetSettings();
    CHECK_EQ(osd::kPositionSides, main::settings().osd.position);
    storage::detach();
}

TEST(settings_file, a_short_read_uses_heap_and_does_not_double_free)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen); // save 1 to a
    main::settings().general.ledgeMaxFrames = 55;
    closeMenu(); // save 2 to b
    storage::detach();

    // Short read on slot 0's header read: slot 0 fails cleanly, slot 1 loads.
    host::card::setShortRead(1);
    boot();
    CHECK_EQ(55, main::settings().general.ledgeMaxFrames);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    storage::detach();

    // Short read on slot 0's body read: slot 0 fails cleanly, slot 1 loads.
    host::card::setShortRead(2);
    boot();
    CHECK_EQ(55, main::settings().general.ledgeMaxFrames);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    storage::detach();
}

TEST(settings_file, corrupt_sequence_is_ignored_and_wrap_around_is_harmless)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u32 size = host::card::size(kFileA);
    u8 good[1024];
    REQUIRE(size <= sizeof(good));
    memcpy(good, host::card::data(kFileA), size);

    // A lone file that failed its checksum must never seed state->sequence.
    header(kFileA)->sequence = 0xFFFFFFFFu;
    host::card::data(kFileA)[80] ^= 0x40; // bad checksum
    u8* block = boot();
    CHECK_EQ(0u, storage::blockState(block)->sequence);
    main::settings().general.ledgeMaxFrames = 44;
    closeMenu();
    REQUIRE(host::card::has(kFileA));
    CHECK_EQ(1u, header(kFileA)->sequence);
    storage::detach();

    // Valid slot A (seq 5) + slot B with valid checksum but corrupt area table (seq 6):
    // slot B is rejected and slot A wins.
    host::card::put(kFileA, good, size);
    header(kFileA)->sequence = 5;
    reseal(kFileA);
    host::card::put(kFileB, good, size);
    header(kFileB)->sequence = 6;
    reinterpret_cast<storage::SettingsHead*>(host::card::data(kFileB) + sizeof(storage::FileHeader))->areaCount = 200;
    reseal(kFileB);
    block = boot();
    CHECK_EQ(5u, storage::blockState(block)->sequence);
    CHECK_EQ(48, main::settings().general.ledgeMaxFrames);
    storage::detach();

    // Wrap-around at 0xFFFFFFFF: next save wraps to 1, and 1 beats 0xFFFFFFFF.
    host::card::remove(kFileB);
    host::card::put(kFileA, good, size);
    header(kFileA)->sequence = 0xFFFFFFFFu;
    reseal(kFileA);
    block = boot();
    CHECK_EQ(0xFFFFFFFFu, storage::blockState(block)->sequence);
    CHECK_EQ(48, main::settings().general.ledgeMaxFrames);
    main::settings().general.ledgeMaxFrames = 58;
    closeMenu();
    REQUIRE(host::card::has(kFileB));
    CHECK_EQ(1u, header(kFileB)->sequence);
    storage::detach();

    block = boot();
    CHECK_EQ(1u, storage::blockState(block)->sequence);
    CHECK_EQ(58, main::settings().general.ledgeMaxFrames);
    main::settings().general.ledgeMaxFrames = 62;
    closeMenu();
    CHECK_EQ(2u, header(kFileA)->sequence);
    storage::detach();

    block = boot();
    CHECK_EQ(2u, storage::blockState(block)->sequence);
    CHECK_EQ(62, main::settings().general.ledgeMaxFrames);
    storage::detach();
}

// ---- the areas --------------------------------------------------------------

TEST(areas, the_table_and_the_bounds)
{
    boot();
    storage::detach();
    const u8* settings = reinterpret_cast<const u8*>(&main::settings());
    u8 out[1024];
    u16 count = 0;
    u32 n = storage::writeAreas(out, sizeof(out), 40, settings, storage::kAllAreas, count);
    CHECK_EQ(22, count);
    CHECK(n > 22 * sizeof(storage::AreaEntry));
    // Every area lies inside what was written, 4-byte aligned, in order.
    const storage::AreaEntry* table = reinterpret_cast<const storage::AreaEntry*>(out);
    u32 next = 40 + 22 * sizeof(storage::AreaEntry);
    for (int i = 0; i < count; i++)
    {
        CHECK_EQ(next, table[i].offset);
        u8 wantGen = table[i].id == storage::kAreaComboTrainer
                         ? 3
                         : ((table[i].id == storage::kAreaCpu || table[i].id == storage::kAreaCpuTables) ? 2 : 1);
        CHECK_EQ(wantGen, table[i].generation);
        next += (table[i].used + 3u) & ~3u;
    }
    CHECK_EQ(40 + n, next);

    // A buffer one byte too small holds nothing.
    CHECK_EQ(0, storage::writeAreas(out, n - 1, 40, settings, storage::kAllAreas, count));
    // A mask picks areas.
    storage::writeAreas(out, sizeof(out), 0, settings, storage::areaBit(storage::kAreaCpu) | storage::areaBit(storage::kAreaOsd),
                        count);
    CHECK_EQ(2, count);

    // Reading: a table or an area outside the file is refused before
    // anything is copied.
    u8 file[1024];
    memset(file, 0, sizeof(file));
    n = storage::writeAreas(file + 40, sizeof(file) - 40, 40, settings, storage::kAllAreas, count);
    Settings into;
    memset(&into, 0x55, sizeof(into));
    Settings untouched = into;
    storage::AreaStats stats;
    CHECK_EQ(31, storage::kMaxAreas);
    CHECK_EQ(48, ui::kMaxPages);
    CHECK(!storage::readAreas(file, 40 + n, 40 + n, 22, reinterpret_cast<u8*>(&into), storage::kAllAreas, stats));
    CHECK(!storage::readAreas(file, 40 + n, 40, storage::kMaxAreas + 1, reinterpret_cast<u8*>(&into),
                              storage::kAllAreas, stats));
    // One byte short of the last area's fields (the padding after them is
    // not part of the area).
    const storage::AreaEntry& last = reinterpret_cast<const storage::AreaEntry*>(file + 40)[21];
    CHECK(!storage::readAreas(file, last.offset + last.used - 1, 40, 22, reinterpret_cast<u8*>(&into),
                              storage::kAllAreas, stats));
    CHECK_SETTINGS(untouched, into);
    CHECK(storage::readAreas(file, 40 + n, 40, 22, reinterpret_cast<u8*>(&into), storage::kAllAreas, stats));
    CHECK_EQ(22, stats.copied);
    CHECK_EQ(0, stats.grown + stats.reset + stats.skipped);
    CHECK(memcmp(&into.osd, &main::settings().osd, sizeof(main::OsdSettings)) == 0);

    // 31-area future table (all 22 real areas + 9 future unknown areas) loads
    // all 22 real areas identically and safely skips the 9 unknown entries, while
    // preserving MenuState cursor/scroll ceilings at ui::kMaxPages == 48.
    u8 wide[1536];
    memset(wide, 0, sizeof(wide));
    storage::AreaEntry* wideTbl = reinterpret_cast<storage::AreaEntry*>(wide + 40);
    memcpy(wideTbl, file + 40, 22 * sizeof(storage::AreaEntry));
    u32 wideData = 40 + 31 * sizeof(storage::AreaEntry);
    for (u16 i = 0; i < 22; i++)
    {
        wideTbl[i].offset = wideData;
        u32 room = (wideTbl[i].used + 3u) & ~3u;
        memcpy(wide + wideData, file + reinterpret_cast<const storage::AreaEntry*>(file + 40)[i].offset, room);
        wideData += room;
    }
    for (u16 i = 22; i < 31; i++)
    {
        wideTbl[i].id = static_cast<u8>(i + 1);
        wideTbl[i].generation = 1;
        wideTbl[i].used = 4;
        wideTbl[i].offset = wideData;
        wideData += 4;
    }
    Settings wideInto;
    memset(&wideInto, 0x55, sizeof(wideInto));
    CHECK(storage::readAreas(wide, wideData, 40, 31, reinterpret_cast<u8*>(&wideInto), storage::kAllAreas, stats));
    CHECK_EQ(22, stats.copied);
    CHECK_EQ(9, stats.skipped);
    CHECK_EQ(0, stats.reset);
    CHECK(memcmp(&wideInto.osd, &main::settings().osd, sizeof(main::OsdSettings)) == 0);

    ui::MenuState menuState;
    menuState.category = 5;
    menuState.railCursor = 3;
    menuState.cursor[ui::kMaxPages - 1] = 12;
    menuState.scroll[ui::kMaxPages - 1] = 4;
    ui::menuReset(ui::labMenu(), menuState);
    CHECK_EQ(0, menuState.cursor[ui::kMaxPages - 1]);
    CHECK_EQ(0, menuState.scroll[ui::kMaxPages - 1]);

    // An area longer than this version knows (a later version added
    // fields): only the bytes this version has fields for are taken.
    u8 later[64];
    memset(later, 0xAA, sizeof(later));
    storage::AreaEntry* entry = reinterpret_cast<storage::AreaEntry*>(later);
    entry->id = storage::kAreaInfoHmn;
    entry->generation = 1;
    entry->used = sizeof(main::InfoSettings) + 8;
    entry->offset = 16;
    memset(&into, 0x55, sizeof(into));
    CHECK(storage::readAreas(later, sizeof(later), 0, 1, reinterpret_cast<u8*>(&into), storage::kAllAreas, stats));
    CHECK_EQ(1, stats.copied);
    CHECK_EQ(0, stats.grown);
    CHECK_EQ(21, stats.reset);
    u32 known = offsetof(main::InfoSettings, reserved);
    const u8* info = reinterpret_cast<const u8*>(&into.info[0]);
    for (u32 i = 0; i < sizeof(main::InfoSettings) * 2; i++)
    {
        if (info[i] != (i < known ? 0xAA : 0x55))
        {
            host::test::fail(__FILE__, __LINE__, "byte %lu from the start of the HMN info area: found %02x", i, info[i]);
            break;
        }
    }
}

// ---- the settings block -----------------------------------------------------

TEST(settings_block, an_unknown_block_is_reset_and_a_known_one_is_kept_and_clamped)
{
    u8* block = host::fakes::block();
    CHECK(main::loadSettings(block)); // all zero: reset
    Settings defaults = main::settings();
    CHECK_EQ(main::kSettingsMagic, defaults.magic);
    CHECK_EQ(main::kSettingsVersion, defaults.version);
    CHECK_EQ(sizeof(Settings), defaults.size);

    main::settings().general.ledgeMaxFrames = 44;
    CHECK(!main::loadSettings(block)); // the next match: kept
    CHECK_EQ(44, main::settings().general.ledgeMaxFrames);

    // An older layout's block, or one of another size: reset.
    main::settings().version = main::kSettingsVersion - 1;
    CHECK(main::loadSettings(block));
    CHECK_SETTINGS(defaults, main::settings());
    main::settings().size = sizeof(Settings) - 4;
    main::settings().general.ledgeMaxFrames = 44;
    CHECK(main::loadSettings(block));
    CHECK_SETTINGS(defaults, main::settings());

    // A kept block with a value out of range: clamped, not reset.
    main::settings().general.ledgeMaxFrames = 250;
    main::settings().general.ledgeHud = 7;
    CHECK(!main::loadSettings(block));
    CHECK_EQ(64, main::settings().general.ledgeMaxFrames);
    CHECK_EQ(1, main::settings().general.ledgeHud);
}

// ---- recorded inputs --------------------------------------------------------

namespace {
    record::Input input(int t)
    {
        record::Input in;
        memset(&in, 0, sizeof(in));
        in.buttons = (t % 3 == 0 ? 0x0100u : 0) | (t % 5 == 0 ? 0x0002u : 0);
        in.x = static_cast<float>((t * 3) % 161 - 80) / 80.0f;
        in.y = static_cast<float>((t * 13) % 161 - 80) / 80.0f;
        in.cx = t % 4 == 0 ? 0.3125f : 0.0f;
        in.cy = t % 6 == 0 ? -1.0f : 0.0f;
        in.l = t % 10 < 3 ? 0.35f : 0.0f;
        in.r = t % 9 == 0 ? 1.0f : 0.0f;
        in.press = static_cast<u8>(t % 7 == 0 ? 1 : 0);
        return in;
    }

    bool sameInput(const record::Input& a, const record::Input& b)
    {
        return a.buttons == b.buttons && memcmp(&a.x, &b.x, 6 * sizeof(float)) == 0 && a.press == b.press;
    }

    void checkSlot(const char* file, int line, const record::Slot& s, int start, int end)
    {
        if (s.start != start || s.end != end)
        {
            host::test::fail(file, line, "the slot holds frames %d..%d, expected %d..%d", s.start, s.end, start, end);
            return;
        }
        for (int t = start; t < end; t++)
        {
            record::Input out;
            if (!record::slotRead(s, t, out) || !sameInput(input(t), out))
            {
                host::test::fail(file, line, "frame %d does not read back as it was written", t);
                return;
            }
        }
    }
#define CHECK_SLOT(slot, start, end) checkSlot(__FILE__, __LINE__, (slot), (start), (end))

    void fill(record::Slot& s, int start, int end)
    {
        for (int t = start; t < end; t++)
        {
            record::slotWrite(s, t, input(t));
        }
    }

    record::Slot* slots()
    {
        record::storageFree();
        if (!record::storageAllocate())
        {
            return NULL;
        }
        return record::slotAt(0, 0);
    }
}

TEST(record_slots, frames_read_back_bit_for_bit)
{
    record::Slot* s = slots();
    REQUIRE(s != NULL);
    CHECK_EQ(1, host::fakes::heapBlocks(Heaps::FighterTechqniq));
    CHECK(record::slotEmpty(*s));
    record::Input out;
    CHECK(!record::slotRead(*s, 0, out));

    fill(*s, 10, 400);
    CHECK_SLOT(*s, 10, 400);
    CHECK_EQ(0, s->lossy);
    CHECK(!record::slotRead(*s, 9, out));
    CHECK(!record::slotRead(*s, 400, out));
    // 161 stick positions a side were written, and a handful of the others.
    CHECK_EQ(161, s->count[record::kTableX]);
    CHECK_EQ(161, s->count[record::kTableY]);
    CHECK_EQ(2, s->count[record::kTableCx]);

    // The last frame of all, and one past it.
    record::slotClear(*s);
    record::slotWrite(*s, record::kMaxFrames - 1, input(1));
    record::slotWrite(*s, record::kMaxFrames, input(2));
    CHECK_EQ(record::kMaxFrames, s->end);
    CHECK_EQ(record::kMaxFrames - 1, s->start);

    // Frames skipped since the slot last ended hold nothing.
    record::slotClear(*s);
    record::slotWrite(*s, 5, input(5));
    record::slotWrite(*s, 9, input(9));
    CHECK_EQ(10, s->end);
    REQUIRE(record::slotRead(*s, 7, out));
    record::Input none;
    memset(&none, 0, sizeof(none));
    CHECK(sameInput(none, out));

    // Dropping the front moves every frame down.
    record::slotClear(*s);
    fill(*s, 0, 100);
    record::slotDropFront(*s, 30);
    CHECK_EQ(0, s->start);
    CHECK_EQ(70, s->end);
    REQUIRE(record::slotRead(*s, 0, out));
    CHECK(sameInput(input(30), out));
    REQUIRE(record::slotRead(*s, 69, out));
    CHECK(sameInput(input(99), out));
    record::slotDropFront(*s, 70);
    CHECK(record::slotEmpty(*s));

    // A copy is the same slot.
    fill(*s, 3, 50);
    record::Slot* other = record::slotAt(1, 5);
    record::slotCopy(*other, *s);
    CHECK_SLOT(*other, 3, 50);

    record::storageFree();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::FighterTechqniq));
    CHECK_LOG("back to baseline: yes");
}

// A table holds 256 values; past that the nearest is stored and the frame
// counted as stored approximately.
TEST(record_slots, a_full_table_stores_the_nearest_value)
{
    record::Slot* s = slots();
    REQUIRE(s != NULL);
    record::Input in;
    memset(&in, 0, sizeof(in));
    for (int t = 0; t < 256; t++)
    {
        in.x = static_cast<float>(t) / 256.0f;
        record::slotWrite(*s, t, in);
    }
    CHECK_EQ(256, s->count[record::kTableX]);
    CHECK_EQ(0, s->lossy);
    // A 257th value, nearest to 100/256.
    in.x = 100.2f / 256.0f;
    record::slotWrite(*s, 256, in);
    CHECK_EQ(1, s->lossy);
    record::Input out;
    REQUIRE(record::slotRead(*s, 256, out));
    CHECK_EQ(100.0f / 256.0f, out.x);
    // A value already in the table is still exact.
    in.x = 7.0f / 256.0f;
    record::slotWrite(*s, 257, in);
    CHECK_EQ(1, s->lossy);
    // Buttons above the 16 bits a frame keeps count as approximate too.
    in.buttons = 0x00010001;
    record::slotWrite(*s, 258, in);
    CHECK_EQ(2, s->lossy);

    // Alter Inputs: an edit with a value new to the full table says so.
    in.buttons = 0;
    in.x = 3.0f / 256.0f;
    CHECK(record::slotEdit(*s, 10, in));
    in.x = 0.99999f;
    CHECK(!record::slotEdit(*s, 10, in));
    CHECK(!record::slotEdit(*s, 400, in)); // outside the slot
    record::storageFree();
}

// ---- the recording file -----------------------------------------------------

namespace {
    const char kRecording[] = "Mario-Kirby-SV-0102-0304.tmr";

    // A match with positions saved and two slots recorded, exported.
    bool exported(Settings& atExport)
    {
        boot();
        if (slots() == NULL)
        {
            return false;
        }
        fill(*record::slotAt(0, 0), 0, 300);
        fill(*record::slotAt(1, 2), 20, 120);
        host::fakes::Recording& r = host::fakes::recording();
        r.positions = true;
        r.who.hmn = 0;
        r.who.cpu = 1;
        record::LitePlacement hmn = {-20.5f, 0.0f, 0.0f, 1.0f, 12.0f, 50.0f, true};
        record::LitePlacement cpu = {35.25f, 10.0f, 0.0f, -1.0f, 80.0f, 0.0f, false};
        r.place[0] = hmn;
        r.place[1] = cpu;
        host::fakes::setPlayer(0, 0x00, 0, 1, 2);
        host::fakes::setPlayer(1, 0x06, 1, 3, 4);
        host::fakes::setStage(0x21);
        // Project+'s StageFiles.asm hook + matched alternate-stage button word
        // (0x8053EFBA, zeroing 0x800B9EA2). Both halves of 0x8053EFB8 are set
        // for host/mem.h, alongside the C2 signature that code_probe checks.
        const u32 sfSite = 0x8094A0F8u;
        const u32 sfBody = 0x80550C28u;
        host::mem::setWord(sfSite, 0x48000000u | (static_cast<u32>(static_cast<s32>(sfBody) - static_cast<s32>(sfSite)) & 0x03FFFFFCu));
        host::mem::setWord(sfBody + 0u, 0x807F0040u);
        host::mem::setWord(sfBody + 4u, 0xA063001Au);
        host::mem::setWord(sfBody + 8u, 0x2C03003Du);
        host::mem::setWord(sfBody + 12u, 0x41820014u);
        host::mem::setWord(0x80951408u, 0x3D808053u);
        host::mem::setWord(0x8095140Cu, 0x618CF000u);
        host::mem::setWord(0x80951410u, 0xA06C0014u);
        host::mem::setWord(0x80951414u, 0x70630004u);
        host::mem::setWord(0x800B9EA0u, 0x00000000u);
        host::mem::setWord(0x8053EFB8u, 0x04000400u);
        Settings& s = main::settings();
        s.recording.randomPercent[0] = 30;
        s.recording.hmnSlot = 1;
        s.recording.cpuSlot = 3;
        s.recording.loop = 1;
        s.cpu.percent = 77;
        s.cpu.lockPercent = 1;
        atExport = s;
        CHECK(storage::exportAvailable());
        storage::exportRecording();
        frames();
        return host::card::has(kRecording);
    }
}

TEST(recording_file, export_writes_the_header_the_browser_lists)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    CHECK_LOG("storage: exported Mario-Kirby-SV-0102-0304.tmr");
    CHECK_LOG("storage: notice: Exported! Load via Mode Select -> Saved Lab Setups");
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network)); // the temporary buffer is back

    const u8* file = host::card::data(kRecording);
    const storage::FileHeader* h = header(kRecording);
    CHECK_EQ(storage::kRecordingMagic, h->magic);
    CHECK_EQ(storage::kRecordingFormat, h->format);
    CHECK_EQ(0, h->sequence);
    CHECK_EQ(storage::padded(h->size), host::card::size(kRecording));
    CHECK_EQ(storage::kOk,
             storage::checkHeader(file, h->size, storage::kRecordingMagic, storage::kRecordingFormat, true));
    // What the browser reads (the first kRecordingListBytes) passes the
    // header check without the rest.
    CHECK_EQ(storage::kOk, storage::checkHeader(file, storage::kRecordingListBytes, storage::kRecordingMagic,
                                                storage::kRecordingFormat, false));

    const storage::RecordingInfo* info = reinterpret_cast<const storage::RecordingInfo*>(file + sizeof(storage::FileHeader));
    CHECK_STR("Mario-Kirby-SV-0102-0304", info->name);
    CHECK_EQ(0x00, info->hmnKind);
    CHECK_EQ(1, info->hmnColorFile);
    CHECK_EQ(2, info->hmnColor);
    CHECK_EQ(0x06, info->cpuKind);
    CHECK_EQ(3, info->cpuColorFile);
    CHECK_EQ(4, info->cpuColor);
    CHECK_EQ(1, info->hasSelect);
    CHECK_EQ(0x21, info->stage);
    CHECK_EQ(0x0400, info->altStage);
    CHECK_EQ(0, info->hazardOff);
    CHECK_EQ(300, info->frames);
    CHECK_EQ(0x01, info->hmnSlots);
    CHECK_EQ(0x04, info->cpuSlots);
    CHECK_EQ(2026, info->year);
    CHECK_EQ(1, info->month);
    CHECK_EQ(2, info->day);
    CHECK_EQ(3, info->hour);
    CHECK_EQ(4, info->minute);
    CHECK_EQ(5, info->second);

    const storage::RecordingHead* head =
        reinterpret_cast<const storage::RecordingHead*>(file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
    CHECK_EQ(3, head->areaCount);
    CHECK_EQ(2, head->slotCount);
    storage::detach();
    record::storageFree();
}

TEST(recording_file, a_second_export_in_the_same_second_gets_another_name)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    storage::exportRecording();
    frames();
    CHECK(host::card::has("Mario-Kirby-SV-0102-0304-2.tmr"));
    storage::detach();
    record::storageFree();
}

TEST(recording_file, export_captures_stage_hazard_off_and_older_files_default_on)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    const storage::RecordingInfo* infoOn =
        reinterpret_cast<const storage::RecordingInfo*>(host::card::data(kRecording) + sizeof(storage::FileHeader));
    CHECK_EQ(0, infoOn->hazardOff);

    // Flip m_isHazardOff (gmGlobalModeMelee+0x29 bit 0x20) on and export again.
    host::fakes::setHazardOff(true);
    storage::exportRecording();
    frames();
    REQUIRE(host::card::has("Mario-Kirby-SV-0102-0304-2.tmr"));
    const u8* offFile = host::card::data("Mario-Kirby-SV-0102-0304-2.tmr");
    const storage::RecordingInfo* infoOff =
        reinterpret_cast<const storage::RecordingInfo*>(offFile + sizeof(storage::FileHeader));
    CHECK_EQ(1, infoOff->hazardOff);
    CHECK_EQ(0, infoOff->hmnSlotsHi);
    CHECK_EQ(0, infoOff->cpuSlotsHi);
    CHECK_EQ(0, infoOff->reserved[0]);

    // Older .tmr files had zeroed reserved[4] at offset 0x5C..0x5F: decode as Hazards ON (0).
    u8 legacy[0x4000];
    u32 onCard = host::card::size("Mario-Kirby-SV-0102-0304-2.tmr");
    REQUIRE(onCard <= sizeof(legacy));
    memcpy(legacy, offFile, onCard);
    memset(legacy + sizeof(storage::FileHeader) + offsetof(storage::RecordingInfo, hazardOff), 0, 4);
    storage::FileHeader* lh = reinterpret_cast<storage::FileHeader*>(legacy);
    lh->checksum = storage::checksum(legacy + storage::kChecksumFrom, lh->size - storage::kChecksumFrom);
    CHECK_EQ(storage::kOk,
             storage::checkHeader(legacy, lh->size, storage::kRecordingMagic, storage::kRecordingFormat, true));
    const storage::RecordingInfo* legacyInfo =
        reinterpret_cast<const storage::RecordingInfo*>(legacy + sizeof(storage::FileHeader));
    CHECK_EQ(0, legacyInfo->hazardOff);

    storage::detach();
    record::storageFree();
}

TEST(recording_file, export_then_import_restores_slots_placements_and_settings)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();

    // The next match: empty slots, default settings, and the menu
    // module's hand-over in the block.
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    Settings defaults = main::settings();
    main::settings().cpu.percent = 150; // this match's own CPU damage
    for (int side = 0; side < record::kSides; side++)
    {
        for (int i = 0; i < record::kSlotCount; i++)
        {
            record::slotClear(*record::slotAt(side, i));
        }
    }
    fill(*record::slotAt(1, 4), 0, 10); // something an import must clear
    storage::Handoff* hand = storage::blockHandoff(block);
    hand->magic = storage::kHandoffMagic;
    hand->size = size;
    strcpy(hand->name, kRecording);
    host::log::clear();
    storage::attach(block);
    CHECK_EQ(0, hand->magic); // taken once
    CHECK_LOG("waits for the match");

    // Not while the match is paused or not running.
    host::fakes::match().paused = true;
    frames();
    CHECK_EQ(0, host::card::reads());
    host::fakes::match().paused = false;
    frames();

    CHECK_LOG("storage: notice: Loaded Mario-Kirby-SV-0102-0304");
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_SLOT(*record::slotAt(0, 0), 0, 300);
    CHECK_SLOT(*record::slotAt(1, 2), 20, 120);
    CHECK(record::slotEmpty(*record::slotAt(1, 4)));
    CHECK(record::slotEmpty(*record::slotAt(0, 1)));

    const host::fakes::Recording& r = host::fakes::recording();
    CHECK_EQ(1, r.imports);
    CHECK(memcmp(&r.imported[0], &r.place[0], sizeof(float) * 6) == 0);
    CHECK_EQ(true, r.imported[0].haveShield);
    CHECK(memcmp(&r.imported[1], &r.place[1], sizeof(float) * 6) == 0);
    CHECK_EQ(false, r.imported[1].haveShield);

    // The Recording and CPU areas come from the file, with active recorded slots
    // coerced into ready-to-play Playback; the CPU's damage and lock stay this match's.
    Settings expected = defaults;
    expected.recording = atExport.recording;
    expected.recording.hmnMode = 2; // Playback (coerced from Off on export/import)
    expected.recording.cpuMode = 3; // Playback (coerced from Off on export/import)
    expected.cpu = atExport.cpu;
    expected.cpuTables = atExport.cpuTables;
    expected.cpu.percent = 150;
    expected.cpu.lockPercent = defaults.cpu.lockPercent;
    CHECK_SETTINGS(expected, main::settings());
    storage::detach();
    record::storageFree();
}

TEST(recording_file, a_damaged_recording_is_refused)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();
    u8 good[0x4000];
    u32 onCard = host::card::size(kRecording);
    REQUIRE(onCard <= sizeof(good));
    memcpy(good, host::card::data(kRecording), onCard);

    static const char* const kWhat[] = {"a changed byte", "cut short on the card", "a slot index past the last",
                                        "a slot longer than the file", "placements outside the file"};
    for (int kind = 0; kind < 5; kind++)
    {
        host::card::put(kRecording, good, onCard);
        u8* file = host::card::data(kRecording);
        storage::RecordingHead* head =
            reinterpret_cast<storage::RecordingHead*>(file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
        storage::SlotHead* first =
            reinterpret_cast<storage::SlotHead*>(file + head->placements + 2 * sizeof(storage::Placement));
        switch (kind)
        {
        case 0:
            file[size - 9] ^= 0x10;
            break;
        case 1:
            host::card::put(kRecording, good, size - 64);
            break;
        case 2:
            first->index = 6;
            reseal(kRecording);
            break;
        case 3:
            first->end = 3000;
            reseal(kRecording);
            break;
        case 4:
            head->placements = size - 8;
            reseal(kRecording);
            break;
        }
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);
        storage::Handoff* hand = storage::blockHandoff(block);
        hand->magic = storage::kHandoffMagic;
        hand->size = size;
        strcpy(hand->name, kRecording);
        host::fakes::recording().imports = 0;
        host::log::clear();
        storage::attach(block);
        frames();
        if (!host::log::contains("storage: notice: Import failed: the file is damaged") || host::fakes::recording().imports != 0)
        {
            host::test::fail(__FILE__, __LINE__, "%s: expected \"Import failed: the file is damaged\" and no import; the mod "
                                                 "logged:\n%s",
                             kWhat[kind], host::log::text());
        }
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        storage::detach();
    }
    record::storageFree();
}

static void runImport(const char* name, u32 size)
{
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    storage::Handoff* hand = storage::blockHandoff(block);
    hand->magic = storage::kHandoffMagic;
    hand->size = size;
    strcpy(hand->name, name);
    host::fakes::recording().imports = 0;
    host::log::clear();
    storage::attach(block);
    frames();
}

static u32 floatBits(float f)
{
    union {
        float f;
        u32 u;
    } v;
    v.f = f;
    return v.u;
}

static float bitsToFloat(u32 u)
{
    union {
        float f;
        u32 u;
    } v;
    v.u = u;
    return v.f;
}

TEST(recording_file, malformed_headers_palettes_and_placements_are_refused)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();
    u8 good[0x4000];
    u32 onCard = host::card::size(kRecording);
    REQUIRE(onCard <= sizeof(good));
    memcpy(good, host::card::data(kRecording), onCard);

    // 1. Files shorter than FileHeader + RecordingInfo + RecordingHead (96, 100)
    //    and a 104-byte file whose placements overlap the header.
    const u32 shortSizes[3] = {storage::kRecordingListBytes, storage::kRecordingListBytes + 4,
                               sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo)
                                   + sizeof(storage::RecordingHead)};
    for (int s = 0; s < 3; s++)
    {
        u8 tiny[128];
        memset(tiny, 0, sizeof(tiny));
        storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(tiny);
        h->magic = storage::kRecordingMagic;
        h->format = storage::kRecordingFormat;
        h->headerSize = sizeof(storage::FileHeader);
        h->size = shortSizes[s];
        h->checksum = storage::checksum(tiny + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
        host::card::put(kRecording, tiny, storage::padded(h->size));
        runImport(kRecording, h->size);
        CHECK_LOG("storage: notice: Import failed: the file is damaged");
        CHECK_EQ(0, host::fakes::recording().imports);
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        storage::detach();
    }

    // 2. Bad palette indices, bad palette floats, and bad placement floats.
    static const char* const kCases[] = {
        "frame x index out of table",  "frame y index out of table",    "frame cx index out of table",
        "frame cy index out of table", "frame lr index out of table",   "palette NaN float",
        "palette Inf float",           "palette out-of-range float",    "lr palette NaN float",
        "placement x NaN",             "placement y Inf",               "placement x out of range",
        "placement lr NaN",            "placement damage NaN",          "placement damage negative",
        "placement damage above 999",  "placement shield NaN",          "placement shield above 200",
        "placement shield below -200", "placements inside header",
    };
    const int kCaseCount = static_cast<int>(sizeof(kCases) / sizeof(kCases[0]));
    for (int kind = 0; kind < kCaseCount; kind++)
    {
        host::card::put(kRecording, good, onCard);
        u8* file = host::card::data(kRecording);
        storage::RecordingHead* head =
            reinterpret_cast<storage::RecordingHead*>(file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
        storage::Placement* place = reinterpret_cast<storage::Placement*>(file + head->placements);
        storage::SlotHead* sh =
            reinterpret_cast<storage::SlotHead*>(file + head->placements + 2 * sizeof(storage::Placement));
        u32* tableX = reinterpret_cast<u32*>(reinterpret_cast<u8*>(sh) + sizeof(storage::SlotHead));
        u32* lrTable = tableX + sh->count[0] + sh->count[1] + sh->count[2] + sh->count[3];
        record::Packed* f0 = reinterpret_cast<record::Packed*>(lrTable + 2 * sh->lrCount);
        switch (kind)
        {
        case 0:
            f0->x = static_cast<u8>(sh->count[0]);
            break;
        case 1:
            f0->y = static_cast<u8>(sh->count[1]);
            break;
        case 2:
            f0->cx = static_cast<u8>(sh->count[2]);
            break;
        case 3:
            f0->cy = static_cast<u8>(sh->count[3]);
            break;
        case 4:
            f0->lr = static_cast<u8>(sh->lrCount);
            break;
        case 5:
            tableX[0] = 0x7FC00000u; // NaN
            break;
        case 6:
            tableX[0] = 0x7F800000u; // +Inf
            break;
        case 7:
            tableX[0] = floatBits(10.0f);
            break;
        case 8:
            lrTable[0] = 0x7FC00000u; // NaN
            break;
        case 9:
            place[0].x = bitsToFloat(0x7FC00000u);
            break;
        case 10:
            place[0].y = bitsToFloat(0x7F800000u);
            break;
        case 11:
            place[0].x = 1e9f;
            break;
        case 12:
            place[1].lr = bitsToFloat(0x7FC00000u);
            break;
        case 13:
            place[0].damage = bitsToFloat(0x7FC00000u);
            break;
        case 14:
            place[0].damage = -1.0f;
            break;
        case 15:
            place[0].damage = 1000.0f;
            break;
        case 16:
            place[0].shield = bitsToFloat(0x7FC00000u);
            break;
        case 17:
            place[0].shield = 250.0f;
            break;
        case 18:
            place[0].shield = -250.0f;
            break;
        case 19:
            head->placements = sizeof(storage::FileHeader);
            break;
        }
        reseal(kRecording);
        // Existing slot 1/5 must not be cleared if the import is refused.
        fill(*record::slotAt(1, 5), 0, 5);
        runImport(kRecording, size);
        if (!host::log::contains("storage: notice: Import failed: the file is damaged")
            || host::fakes::recording().imports != 0)
        {
            host::test::fail(__FILE__, __LINE__, "%s: expected damaged notice and no import; logged:\n%s", kCases[kind],
                             host::log::text());
        }
        CHECK(!record::slotEmpty(*record::slotAt(1, 5)));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        storage::detach();
    }
    record::storageFree();
}

// Misaligned head->placements (not 4-byte aligned, which faults lfs on PowerPC
// 750CL) or placements overlapping the area table must be rejected cleanly.
TEST(recording_file, misaligned_or_overlapping_placements_rejected)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    u32 onCard = host::card::size(kRecording);
    u8 good[0x4000];
    REQUIRE(onCard <= sizeof(good));
    memcpy(good, host::card::data(kRecording), onCard);
    storage::detach();

    const u32 table = storage::kRecordingHeadBytes;
    const u32 badOffsets[2] = {table + 1u, table};
    for (int i = 0; i < 2; i++)
    {
        host::card::put(kRecording, good, onCard);
        u8* file = host::card::data(kRecording);
        storage::RecordingHead* head =
            reinterpret_cast<storage::RecordingHead*>(file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
        REQUIRE(head->areaCount > 0);
        head->placements = badOffsets[i];
        reseal(kRecording);
        fill(*record::slotAt(1, 5), 0, 5);
        runImport(kRecording, size);
        CHECK_LOG("storage: notice: Import failed: the file is damaged");
        CHECK_EQ(0, host::fakes::recording().imports);
        CHECK(!record::slotEmpty(*record::slotAt(1, 5)));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        storage::detach();
    }
    record::storageFree();
}

// Shield is only meaningful when haveShield is set (earlier exports left it
// uninitialised when no shield was read), and a save on a shield-break frame
// can hold a negative shield. Both must load.
TEST(recording_file, unshielded_garbage_and_negative_shield_load)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    u32 onCard = host::card::size(kRecording);
    u8 good[16384];
    REQUIRE(onCard <= sizeof(good));
    memcpy(good, host::card::data(kRecording), onCard);
    storage::detach();

    // 1. haveShield == 0 with NaN in shield (and boundary damage/lr/pos) loads.
    host::card::put(kRecording, good, onCard);
    u8* file = host::card::data(kRecording);
    storage::RecordingHead* head =
        reinterpret_cast<storage::RecordingHead*>(file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
    storage::Placement* place = reinterpret_cast<storage::Placement*>(file + head->placements);
    place[0].haveShield = 0;
    place[0].shield = bitsToFloat(0x7FC00000u); // NaN
    place[0].damage = 999.0f;
    place[0].lr = 0.0f;
    place[0].x = -3500.0f;
    reseal(kRecording);
    runImport(kRecording, size);
    CHECK_LOG("storage: notice: Loaded Mario-Kirby-SV-0102-0304");
    CHECK_EQ(1, host::fakes::recording().imports);
    CHECK(!host::fakes::recording().imported[0].haveShield);
    CHECK_EQ(0.0f, host::fakes::recording().imported[0].shield);
    CHECK_EQ(999.0f, host::fakes::recording().imported[0].damage);
    CHECK_EQ(-3500.0f, host::fakes::recording().imported[0].x);
    storage::detach();

    // 2. haveShield == 1 with negative shield (shield-break frame) loads.
    host::card::put(kRecording, good, onCard);
    file = host::card::data(kRecording);
    head = reinterpret_cast<storage::RecordingHead*>(file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
    place = reinterpret_cast<storage::Placement*>(file + head->placements);
    place[0].haveShield = 1;
    place[0].shield = -15.0f;
    reseal(kRecording);
    runImport(kRecording, size);
    CHECK_LOG("storage: notice: Loaded Mario-Kirby-SV-0102-0304");
    CHECK_EQ(1, host::fakes::recording().imports);
    CHECK(host::fakes::recording().imported[0].haveShield);
    CHECK_EQ(-15.0f, host::fakes::recording().imported[0].shield);
    storage::detach();
    record::storageFree();
}

TEST(recording_file, unterminated_info_name_does_not_overread)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();

    u8* file = host::card::data(kRecording);
    storage::RecordingInfo* info = reinterpret_cast<storage::RecordingInfo*>(file + sizeof(storage::FileHeader));
    memset(info->name, 'A', sizeof(info->name));
    info->hmnKind = 'B';
    reseal(kRecording);

    runImport(kRecording, size);
    CHECK_EQ(1, host::fakes::recording().imports);
    CHECK(!host::log::contains("AB"));
    CHECK_LOG("storage: notice: Loaded AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n");
    storage::detach();
    record::storageFree();
}

// Importing a recording that carries Advanced Counter tables must refresh the
// Advanced Counter page's working copy to Hit 1's imported values, so editing
// one row on Hit 1 does not overwrite the imported hit with stale values.
TEST(recording_file, import_refreshes_advanced_counter_page)
{
    // Export a legitimate recording where Hit 1 was edited to Custom and the
    // player then viewed Hit 2 before exporting.
    boot();
    REQUIRE(slots() != NULL);
    fill(*record::slotAt(0, 0), 0, 60);
    host::fakes::Recording& r = host::fakes::recording();
    r.positions = true;
    r.who.hmn = 0;
    r.who.cpu = 1;
    record::LitePlacement hmn = {-20.0f, 0.0f, 0.0f, 1.0f, 0.0f, 60.0f, true};
    record::LitePlacement cpuP = {20.0f, 0.0f, 0.0f, -1.0f, 0.0f, 60.0f, true};
    r.place[0] = hmn;
    r.place[1] = cpuP;
    host::fakes::setPlayer(0, 0x00, 0, 0, 0);
    host::fakes::setPlayer(1, 0x06, 1, 0, 0);
    host::fakes::setStage(0x21);
    Settings& exp = main::settings();
    cpu::advancedAttach();
    exp.cpu.options.advHit = 1;
    exp.cpu.options.advLogic = cpu::kLogicCustom;
    exp.cpu.options.advGround = 13;
    exp.cpu.options.advAir = 11;
    exp.cpu.options.advShield = 4;
    exp.cpu.options.advDelayGround = 5;
    exp.cpu.options.advDelayAir = 6;
    exp.cpu.options.advDelayShield = 7;
    cpu::advancedValueChanged();
    // Switch page view to Hit 2 before exporting (Hit 2 remains Default).
    exp.cpu.options.advHit = 2;
    cpu::advancedHitChanged();
    storage::exportRecording();
    frames();
    REQUIRE(host::card::has(kRecording));
    u32 size = header(kRecording)->size;
    storage::detach();

    // Next match: Hit 1 starts with different pre-import values, then imports.
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    Settings& s = main::settings();
    s.cpuTables.hits[0].logic = cpu::kLogicDisable;
    s.cpuTables.hits[0].action[0] = 3;
    cpu::advancedAttach();
    storage::Handoff* hand = storage::blockHandoff(block);
    hand->magic = storage::kHandoffMagic;
    hand->size = size;
    strcpy(hand->name, kRecording);
    storage::attach(block);
    frames();

    CHECK_LOG("storage: notice: Loaded Mario-Kirby-SV-0102-0304");
    CHECK_EQ(1, s.cpu.options.advHit);
    CHECK_EQ(static_cast<int>(cpu::kLogicCustom), static_cast<int>(s.cpu.options.advLogic));
    CHECK_EQ(13, s.cpu.options.advGround);
    CHECK_EQ(11, s.cpu.options.advAir);
    CHECK_EQ(4, s.cpu.options.advShield);
    CHECK_EQ(5, s.cpu.options.advDelayGround);
    CHECK_EQ(6, s.cpu.options.advDelayAir);
    CHECK_EQ(7, s.cpu.options.advDelayShield);

    // Editing one row on Hit 1 must preserve the rest of Hit 1's imported values.
    s.cpu.options.advDelayGround = 9;
    cpu::advancedValueChanged();
    CHECK_EQ(static_cast<int>(cpu::kLogicCustom), static_cast<int>(s.cpuTables.hits[0].logic));
    CHECK_EQ(13, s.cpuTables.hits[0].action[0]);
    CHECK_EQ(11, s.cpuTables.hits[0].action[1]);
    CHECK_EQ(4, s.cpuTables.hits[0].action[2]);
    CHECK_EQ(9, s.cpuTables.hits[0].delay[0]);
    CHECK_EQ(6, s.cpuTables.hits[0].delay[1]);
    CHECK_EQ(7, s.cpuTables.hits[0].delay[2]);
    storage::detach();
    record::storageFree();
}

TEST(recording_file, imported_out_of_range_settings_are_sanitized)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();

    u8* file = host::card::data(kRecording);
    const storage::RecordingHead* head =
        reinterpret_cast<const storage::RecordingHead*>(file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));
    const storage::AreaEntry* table = reinterpret_cast<const storage::AreaEntry*>(
        file + sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo) + sizeof(storage::RecordingHead));
    for (int i = 0; i < head->areaCount; i++)
    {
        if (table[i].id == storage::kAreaCpuTables)
        {
            cpu::CpuTables* t = reinterpret_cast<cpu::CpuTables*>(file + table[i].offset);
            for (int h = 0; h < cpu::kAdvancedHits; h++)
            {
                t->hits[h].logic = 200;
                t->hits[h].action[0] = 200;
                t->hits[h].action[1] = 200;
                t->hits[h].action[2] = 200;
                t->hits[h].delay[0] = 200;
                t->hits[h].delay[1] = 200;
                t->hits[h].delay[2] = 200;
            }
        }
    }
    reseal(kRecording);

    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    main::loadSettings(block);
    storage::Handoff* hand = storage::blockHandoff(block);
    hand->magic = storage::kHandoffMagic;
    hand->size = size;
    strcpy(hand->name, kRecording);
    storage::attach(block);
    frames();

    CHECK_LOG("storage: notice: Loaded Mario-Kirby-SV-0102-0304");
    const Settings& s = main::settings();
    for (int h = 0; h < cpu::kAdvancedHits; h++)
    {
        CHECK(s.cpuTables.hits[h].logic <= cpu::kLogicCustom);
        CHECK(s.cpuTables.hits[h].action[0] < ui::pages::kCounterGroundSize);
        CHECK(s.cpuTables.hits[h].action[1] < ui::pages::kCounterAirSize);
        CHECK(s.cpuTables.hits[h].action[2] < ui::pages::kCounterShieldSize);
        for (int k = 0; k < 3; k++)
        {
            CHECK(s.cpuTables.hits[h].delay[k] <= 99);
        }
    }
    storage::detach();
    record::storageFree();
}

TEST(recording_file, what_export_and_import_refuse)
{
    boot();
    // No positions saved.
    CHECK(!storage::exportAvailable());
    storage::exportRecording();
    CHECK_LOG("storage: notice: Export: save positions first");
    CHECK_EQ(0, host::card::writes());
    storage::detach();

    // A hand-over whose size no recording can have.
    u8* block = host::fakes::block();
    storage::Handoff* hand = storage::blockHandoff(block);
    hand->magic = storage::kHandoffMagic;
    hand->size = 12;
    strcpy(hand->name, "x.tmr");
    host::log::clear();
    storage::attach(block);
    CHECK_LOG("storage: import x.tmr refused: size 12");
    frames();
    CHECK_EQ(0, host::card::reads());
    storage::detach();

    // No room for the file in memory: given up after the wait, and said.
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();
    hand = storage::blockHandoff(host::fakes::block());
    hand->magic = storage::kHandoffMagic;
    hand->size = size;
    strcpy(hand->name, kRecording);
    host::fakes::setHeapRoom(Heaps::Network, 64);
    host::log::clear();
    storage::attach(host::fakes::block());
    frames(1000);
    CHECK_LOG("storage: notice: Import failed: not enough memory");
    CHECK_EQ(0, host::card::reads());
    storage::detach();
    record::storageFree();
}

TEST(recording_file, coexists_with_resident_network_buffers)
{
    // Resident extra working buffers (~32 KiB) in Heaps::Network must coexist
    // cleanly with recording export and import when headroom remains >= 512 KiB.
    host::fakes::setHeapRoom(Heaps::Network, 0x143800);
    void* resident = gfMemoryPool::alloc(gfHeapManager::getHeap(Heaps::Network), 32768, 32);
    REQUIRE(resident != NULL);
    CHECK_EQ(1, host::fakes::heapBlocks(Heaps::Network));

    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();

    runImport(kRecording, size);
    CHECK_EQ(1, host::fakes::recording().imports);
    CHECK_EQ(1, host::fakes::heapBlocks(Heaps::Network));
    storage::detach();
    record::storageFree();

    // During costume decompression (~0x37D40 left in Network), import waits out
    // the headroom reserve instead of allocating.
    storage::Handoff* hand = storage::blockHandoff(host::fakes::block());
    hand->magic = storage::kHandoffMagic;
    hand->size = size;
    strcpy(hand->name, kRecording);
    host::fakes::setHeapRoom(Heaps::Network, 0x37D40 + 32768);
    int readsBefore = host::card::reads();
    host::log::clear();
    storage::attach(host::fakes::block());
    frames(1000);
    CHECK_LOG("storage: notice: Import failed: not enough memory");
    CHECK_EQ(readsBefore, host::card::reads());
    storage::detach();
    record::storageFree();

    free(resident);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
}

TEST(recording_file, a_short_read_does_not_double_free)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    u32 size = header(kRecording)->size;
    storage::detach();

    host::card::setShortRead(1);
    runImport(kRecording, size);
    CHECK_LOG("storage: notice: Import failed: the file is damaged");
    CHECK_EQ(0, host::fakes::recording().imports);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    storage::detach();
    record::storageFree();
}

TEST(recording_file, browser_short_read_uses_heap_and_does_not_double_free)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    storage::detach();
    record::storageFree();

    // Header read hits a short read: must use a heap buffer and not double-free.
    menu::setupBrowser::attach();
    host::card::setShortRead(1);
    menu::setupBrowser::open(0);
    for (int i = 0; i < 6; i++)
    {
        menu::setupBrowser::update();
    }
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    menu::setupBrowser::detach();

    // Header read succeeds, then A triggers whole-file verify which hits a short read.
    menu::setupBrowser::attach();
    host::card::setShortRead(2);
    menu::setupBrowser::open(0);
    for (int i = 0; i < 6; i++)
    {
        menu::setupBrowser::update();
    }
    menu::setupBrowser::Input in = {0, 0, 0, 0};
    bool starting = false;
    menu::setupBrowser::step(0, in, starting); // clears s_waitRelease
    in.pressed = 0x100;                // A: startVerify
    menu::setupBrowser::step(0, in, starting);
    for (int i = 0; i < 6; i++)
    {
        menu::setupBrowser::update();
    }
    CHECK(!starting);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    menu::setupBrowser::detach();
}

TEST(recording_file, browser_readable_sort_custom_name_costumes_replay_tag_and_delete_color)
{
    Settings atExport;
    REQUIRE(exported(atExport));
    const u8* orig = host::card::data(kRecording);
    u32 origSize = host::card::size(kRecording);
    REQUIRE(orig != NULL && origSize > sizeof(storage::FileHeader) + sizeof(storage::RecordingInfo));

    // Build three valid .tmr files with different timestamps, a PC-renamed filename,
    // and the replay-moment origin flag to verify browser sorting & metadata display.
    static u8 olderBuf[8192];
    static u8 newerBuf[8192];
    static u8 customBuf[8192];
    REQUIRE(origSize <= sizeof(olderBuf));
    memcpy(olderBuf, orig, origSize);
    memcpy(newerBuf, orig, origSize);
    memcpy(customBuf, orig, origSize);

    // 1. Alphabetically high filename ("Zelda-...") with OLDER timestamp (2026-01-01 08:00).
    {
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(olderBuf);
        storage::RecordingInfo* ri = reinterpret_cast<storage::RecordingInfo*>(olderBuf + sizeof(storage::FileHeader));
        memset(ri->name, 0, sizeof(ri->name));
        snprintf(ri->name, sizeof(ri->name), "Zelda-Marth-BF-0101-0800");
        ri->hmnKind = 0x0E; // Zelda
        ri->cpuKind = 0x13; // Marth
        ri->hmnColor = 0;   // Costume 1 (1-based display)
        ri->cpuColor = 2;   // Costume 3 (1-based display)
        ri->year = 2026;
        ri->month = 1;
        ri->day = 1;
        ri->hour = 8;
        ri->minute = 0;
        ri->second = 0;
        ri->reserved[0] = 0;
        fh->checksum = storage::checksum(olderBuf + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);
    }

    // 2. Alphabetically lower filename ("Fox-...") with NEWER timestamp (2026-12-09 18:30)
    //    plus From Match Replay origin flag.
    {
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(newerBuf);
        storage::RecordingInfo* ri = reinterpret_cast<storage::RecordingInfo*>(newerBuf + sizeof(storage::FileHeader));
        memset(ri->name, 0, sizeof(ri->name));
        snprintf(ri->name, sizeof(ri->name), "Fox-Falco-FD-1209-1830");
        ri->hmnKind = 0x07; // Fox
        ri->cpuKind = 0x15; // Falco
        ri->hmnColor = 0;   // Costume 1
        ri->cpuColor = 1;   // Costume 2
        ri->stage = 0x02;   // Final Destination
        ri->year = 2026;
        ri->month = 12;
        ri->day = 9;
        ri->hour = 18;
        ri->minute = 30;
        ri->second = 0;
        ri->reserved[0] = static_cast<u8>(storage::kRecordingInfoFlagReplayMoment);
        fh->checksum = storage::checksum(newerBuf + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);
    }

    // 3. PC-renamed filename ("edgeguard_drill.tmr") whose info.name still holds the
    //    original auto-name, with middle timestamp (2026-06-15 12:00).
    {
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(customBuf);
        storage::RecordingInfo* ri = reinterpret_cast<storage::RecordingInfo*>(customBuf + sizeof(storage::FileHeader));
        memset(ri->name, 0, sizeof(ri->name));
        snprintf(ri->name, sizeof(ri->name), "Mario-Kirby-SV-0615-1200");
        ri->year = 2026;
        ri->month = 6;
        ri->day = 15;
        ri->hour = 12;
        ri->minute = 0;
        ri->second = 0;
        ri->reserved[0] = 0;
        fh->checksum = storage::checksum(customBuf + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);
    }

    storage::detach();
    record::storageFree();
    host::card::reset();
    host::card::put("Zelda-Marth-BF-0101-0800.tmr", olderBuf, origSize);
    host::card::put("Fox-Falco-FD-1209-1830.tmr", newerBuf, origSize);
    host::card::put("edgeguard_drill.tmr", customBuf, origSize);

    menu::setupBrowser::attach();
    menu::setupBrowser::open(0, gfPadType::GCC);
    for (int i = 0; i < 20; i++)
    {
        menu::setupBrowser::update();
    }

    // Draw row 0: MUST be newest timestamp (Fox vs Falco), NOT Zelda!
    host::canvas::clear();
    menu::setupBrowser::draw();
    bool sawTitle = false;
    bool sawCostume1Based = false;
    bool sawReplayTag = false;
    bool sawSlotCount = false;
    bool sawCustomName = false;
    float foxY = -1.0f;
    float customY = -1.0f;
    float zeldaY = -1.0f;
    for (int i = 0; i < host::canvas::runs(); i++)
    {
        const host::canvas::Run& run = host::canvas::run(i);
        if (strcmp(run.text, "Saved Lab Setups") == 0) sawTitle = true;
        if (strstr(run.text, "Fox (Costume 1) vs Falco (Costume 2)") != NULL) sawCostume1Based = true;
        if (strstr(run.text, "From Match Replay") != NULL) sawReplayTag = true;
        if (strstr(run.text, "2 Slots  P1: 1  CPU: 3") != NULL) sawSlotCount = true;
        if (strcmp(run.text, "Fox vs Falco") == 0 && foxY < 0.0f) foxY = run.y;
        if (strcmp(run.text, "edgeguard_drill") == 0)
        {
            sawCustomName = true;
            if (customY < 0.0f) customY = run.y;
        }
        if (strcmp(run.text, "Zelda vs Marth") == 0 && zeldaY < 0.0f) zeldaY = run.y;
    }
    CHECK(sawTitle);
    CHECK(sawCostume1Based);
    CHECK(sawReplayTag);
    CHECK(sawSlotCount);
    CHECK(sawCustomName);
    CHECK(foxY > 0.0f && customY > foxY && zeldaY > customY);

    // X is no longer a delete hotkey: verify X does nothing, then navigate down to explicit
    // Delete Setup row (row 3), cycle target back to row 0 (Fox-Falco-FD-1209-1830.tmr),
    // and 2-tap A to confirm delete; status message MUST render in green kOk (0x8DFF6EFF), NOT red!
    menu::setupBrowser::Input in = {0, 0, 0, 0, gfPadType::GCC};
    bool starting = false;
    menu::setupBrowser::step(0, in, starting); // clear waitRelease
    in.pressed = 0x0400; // GCC X -> ignored (no confirm armed)
    menu::setupBrowser::step(0, in, starting);
    in.pressed = 0;
    for (int stepDown = 0; stepDown < 3; stepDown++)
    {
        in.held = 0x0004; // D-Pad Down
        menu::setupBrowser::step(0, in, starting);
        in.held = 0;
        menu::setupBrowser::step(0, in, starting);
    }
    // On Delete Setup row: s_deleteTarget is 2 (last hovered file); press Left twice to select target 0.
    for (int stepLeft = 0; stepLeft < 2; stepLeft++)
    {
        in.held = 0x0001; // D-Pad Left
        menu::setupBrowser::step(0, in, starting);
        in.held = 0;
        menu::setupBrowser::step(0, in, starting);
    }
    in.pressed = 0x0100; // GCC A (1st tap) -> askDelete
    menu::setupBrowser::step(0, in, starting);
    // Directional cancel during confirm MUST NOT fall through to page/back/confirm on the same frame:
    // press D-Pad Right + L (pagePrev) simultaneously while armed -> disarms confirm & moves target to 1,
    // staying open and never jumping pages or deleting.
    in.held = 0x0002; // D-Pad Right (target 0 -> 1, clears confirm)
    in.pressed = 0x0040; // GCC L (pagePrev) on the same frame
    menu::setupBrowser::step(0, in, starting);
    CHECK(menu::setupBrowser::isOpen());
    CHECK(!starting);
    in.held = 0;
    in.pressed = 0;
    menu::setupBrowser::step(0, in, starting);
    // Step target back Left (1 -> 0), then 2-tap A to confirm delete of target 0 cleanly.
    in.held = 0x0001; // D-Pad Left (target 1 -> 0)
    menu::setupBrowser::step(0, in, starting);
    in.held = 0;
    menu::setupBrowser::step(0, in, starting);
    in.pressed = 0x0100; // GCC A (1st tap) -> askDelete
    menu::setupBrowser::step(0, in, starting);
    in.pressed = 0x0100; // GCC A (2nd tap) -> doDelete
    menu::setupBrowser::step(0, in, starting);
    for (int i = 0; i < 8; i++)
    {
        menu::setupBrowser::update();
    }
    host::canvas::clear();
    menu::setupBrowser::draw();
    u32 deletedColor = 0u;
    for (int i = 0; i < host::canvas::runs(); i++)
    {
        const host::canvas::Run& run = host::canvas::run(i);
        if (strstr(run.text, "Deleted Fox-Falco-FD-1209-1830.tmr.") != NULL)
        {
            deletedColor = run.color;
            break;
        }
    }
    CHECK_EQ(0x8DFF6EFFu, deletedColor);

    menu::setupBrowser::detach();
}

// ---- the file helpers -------------------------------------------------------

TEST(file_io, paths_checksum_and_listing)
{
    boot();
    storage::detach();
    char path[storage::kPathMax];
    CHECK(storage::makePath(path, "settings-a.bin", true));
    CHECK_STR("sd:/Project+/tm/settings-a.bin", path);
    CHECK(storage::makePath(path, "x.tmr", false));
    CHECK_STR("/Project+/tm/x.tmr", path);
    // A name that does not fit is refused, not cut.
    char longName[120];
    memset(longName, 'n', sizeof(longName) - 1);
    longName[sizeof(longName) - 1] = '\0';
    CHECK(!storage::makePath(path, longName, true));

    // FNV-1a, 32 bits: the published values for "" and "a".
    CHECK_EQ(0x811C9DC5u, storage::checksum("", 0));
    CHECK_EQ(0xE40C292Cu, storage::checksum("a", 1));
    CHECK_EQ(32, storage::padded(1));
    CHECK_EQ(32, storage::padded(32));
    CHECK_EQ(64, storage::padded(33));

    CHECK_STR("the file is damaged", storage::resultText(storage::kCorrupt));
    CHECK_STR("?", storage::resultText(storage::kResultCount));
    CHECK_STR("?", storage::resultText(-1));

    // Listing by suffix, and sizes.
    host::card::put("one.tmr", "12345678", 8);
    host::card::put("two.tmr", "1234", 4);
    host::card::put("settings-a.bin", "1", 1);
    struct Seen {
        static void each(const char* name, u32 size, void* ctx)
        {
            int* total = static_cast<int*>(ctx);
            total[0]++;
            total[1] += static_cast<int>(size);
            total[2] += strcmp(name, "one.tmr") == 0 || strcmp(name, "two.tmr") == 0 ? 1 : 0;
        }
    };
    int total[3] = {0, 0, 0};
    CHECK_EQ(2, storage::listFiles(storage::kRecordingSuffix, Seen::each, total));
    CHECK_EQ(2, total[0]);
    CHECK_EQ(12, total[1]);
    CHECK_EQ(2, total[2]);
    CHECK_EQ(8, storage::fileSize("one.tmr"));
    CHECK_EQ(-1, storage::fileSize("three.tmr"));
    CHECK(storage::exists("two.tmr"));

    // A read of more than the file holds is answered without asking the
    // game; a missing file likewise.
    storage::Job job;
    u8 into[64];
    int status = 0;
    CHECK(job.read("two.tmr", into, 8));
    CHECK_EQ(storage::kCorrupt, job.wait(10, status));
    CHECK(job.read("three.tmr", into, 8));
    CHECK_EQ(storage::kMissing, job.wait(10, status));
    CHECK_EQ(0, host::card::reads());
    CHECK(job.read("one.tmr", into, 8));
    CHECK_EQ(storage::kOk, job.wait(10, status));
    CHECK(memcmp(into, "12345678", 8) == 0);

    // One request at a time; a slow one is "busy" until it is done.
    host::card::setDelay(5);
    CHECK(job.remove("one.tmr"));
    CHECK(!job.read("two.tmr", into, 4));
    CHECK_EQ(storage::kBusy, job.wait(2, status));
    CHECK_EQ(storage::kOk, job.wait(10, status));
    CHECK(!host::card::has("one.tmr"));
}

TEST(settings_file, quick_setup_partial_file_boots_silently_without_notice)
{
    host::card::reset();
    menu::quickSetup::QuickSetupData qd;
    menu::quickSetup::defaultQuickSetupData(qd);
    qd.general.frameMeter = 1;
    qd.display.inputViewer = 1;
    qd.display.hitboxes = 3;
    qd.osd.timingBar = 2;

    u8 file[storage::kSettingsFileCap];
    u32 sz = 0;
    REQUIRE(menu::quickSetup::patchQuickSetupAreasInFile(NULL, 0, qd, file, sizeof(file), 5, sz));
    host::card::put(kFileA, file, sz);

    storage::noticeClear();
    boot();
    CHECK(!storage::noticeActive());
    CHECK_LOG("3 areas, 0 with new fields");
    CHECK_EQ(1, static_cast<int>(main::settings().general.frameMeter));
    CHECK_EQ(1, static_cast<int>(main::settings().display.inputViewer));
    CHECK_EQ(0, static_cast<int>(main::settings().display.hitboxes)); // session-only: stays Off on boot
    CHECK_EQ(2, static_cast<int>(main::settings().osd.timingBar));
    CHECK_EQ(static_cast<int>(main::kAdvanceL), static_cast<int>(main::settings().controls.advanceButton));
    storage::detach();

    // defaultCpuSettings() must match main::resetSettings().cpu byte-for-byte.
    main::resetSettings();
    main::CpuSettings defCpu;
    menu::quickSetup::defaultCpuSettings(defCpu);
    CHECK(memcmp(&defCpu, &main::settings().cpu, sizeof(defCpu)) == 0);

    // Fresh SD with P+ Tech OSD enabled persists kAreaCpu (4-area Quick Setup partial file) silently.
    host::card::reset();
    qd.techTrackerOsd = 1;
    REQUIRE(menu::quickSetup::patchQuickSetupAreasInFile(NULL, 0, qd, file, sizeof(file), 6, sz));
    host::card::put(kFileA, file, sz);
    storage::noticeClear();
    boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(main::settings().cpu.options.techTrackerOsd));
    CHECK_EQ(60, static_cast<int>(main::settings().cpu.options.shieldHealth));
    storage::detach();

    // Existing 16-area v2 save with genuine pre-Commit-3 kAreaOsd.used == 30 (and missing Areas 17 & 18)
    // upgrades silently with force = 1 and zero older-version notice.
    host::card::reset();
    Settings full16;
    choose(full16);
    memset(file, 0, sizeof(file));
    {
        storage::FileHeader* h16 = reinterpret_cast<storage::FileHeader*>(file);
        storage::SettingsHead* hd16 = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
        u32 at16 = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 ac16 = 0;
        u32 mask16 = storage::kAllAreas
                     & ~(storage::areaBit(storage::kAreaOsdPresets) | storage::areaBit(storage::kAreaDrillOsds)
                         | storage::areaBit(storage::kAreaInputViewer) | storage::areaBit(storage::kAreaFighterKits)
                         | storage::areaBit(storage::kAreaReplayControls)
                         | storage::areaBit(storage::kAreaInputHistory));
        u32 b16 = storage::writeAreas(file + at16, sizeof(file) - at16, at16, reinterpret_cast<const u8*>(&full16),
                                      mask16, ac16);
        REQUIRE(b16 > 0 && ac16 == 16);
        storage::AreaEntry* tbl16 = reinterpret_cast<storage::AreaEntry*>(file + at16);
        for (u16 k = 0; k < ac16; k++)
        {
            if (tbl16[k].id == storage::kAreaOsd)
            {
                tbl16[k].used = static_cast<u8>(offsetof(main::OsdSettings, colorblindMode));
            }
        }
        hd16->areaCount = ac16;
        hd16->layout = main::kSettingsVersion;
        h16->magic = storage::kSettingsMagic;
        h16->format = storage::kSettingsFormat;
        h16->headerSize = sizeof(storage::FileHeader);
        h16->size = at16 + b16;
        h16->sequence = 7;
        h16->checksum = storage::checksum(file + storage::kChecksumFrom, h16->size - storage::kChecksumFrom);
        host::card::put(kFileA, file, h16->size);
    }
    storage::noticeClear();
    u8* blk16 = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(blk16)->force));
    closeMenu();
    REQUIRE(host::card::has(kFileB));
    CHECK_EQ(22, static_cast<int>(reinterpret_cast<const storage::SettingsHead*>(
                                      host::card::data(kFileB) + sizeof(storage::FileHeader))
                                      ->areaCount));
    storage::detach();

    // Existing 17-area pre-Commit-3 v2 save (kAreaOsd.used == 30, missing Areas 18..20) also upgrades silently with force = 1.
    host::card::reset();
    memset(file, 0, sizeof(file));
    {
        storage::FileHeader* h17 = reinterpret_cast<storage::FileHeader*>(file);
        storage::SettingsHead* hd17 = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
        u32 at17 = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 ac17 = 0;
        u32 mask17 = storage::kAllAreas
                     & ~(storage::areaBit(storage::kAreaDrillOsds) | storage::areaBit(storage::kAreaInputViewer)
                         | storage::areaBit(storage::kAreaFighterKits)
                         | storage::areaBit(storage::kAreaReplayControls)
                         | storage::areaBit(storage::kAreaInputHistory));
        u32 b17 = storage::writeAreas(file + at17, sizeof(file) - at17, at17, reinterpret_cast<const u8*>(&full16),
                                      mask17, ac17);
        REQUIRE(b17 > 0 && ac17 == 17);
        storage::AreaEntry* tbl17 = reinterpret_cast<storage::AreaEntry*>(file + at17);
        for (u16 k = 0; k < ac17; k++)
        {
            if (tbl17[k].id == storage::kAreaOsd)
            {
                tbl17[k].used = static_cast<u8>(offsetof(main::OsdSettings, colorblindMode));
            }
        }
        hd17->areaCount = ac17;
        hd17->layout = main::kSettingsVersion;
        h17->magic = storage::kSettingsMagic;
        h17->format = storage::kSettingsFormat;
        h17->headerSize = sizeof(storage::FileHeader);
        h17->size = at17 + b17;
        h17->sequence = 8;
        h17->checksum = storage::checksum(file + storage::kChecksumFrom, h17->size - storage::kChecksumFrom);
        host::card::put(kFileA, file, h17->size);
    }
    storage::noticeClear();
    u8* blk17 = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(blk17)->force));
    CHECK_EQ(static_cast<int>(main::kColorblindOff), static_cast<int>(main::settings().osd.colorblindMode));
    storage::detach();

    // Existing 19-area v2 save (missing Area 20 kAreaFighterKits) upgrades silently with force = 1
    // and then persists Area 20 cleanly on closeMenu().
    host::card::reset();
    memset(file, 0, sizeof(file));
    {
        storage::FileHeader* h19 = reinterpret_cast<storage::FileHeader*>(file);
        storage::SettingsHead* hd19 = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
        u32 at19 = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 ac19 = 0;
        u32 mask19 = storage::kAllAreas
                     & ~(storage::areaBit(storage::kAreaFighterKits)
                         | storage::areaBit(storage::kAreaReplayControls)
                         | storage::areaBit(storage::kAreaInputHistory));
        u32 b19 = storage::writeAreas(file + at19, sizeof(file) - at19, at19, reinterpret_cast<const u8*>(&full16),
                                      mask19, ac19);
        REQUIRE(b19 > 0 && ac19 == 19);
        hd19->areaCount = ac19;
        hd19->layout = main::kSettingsVersion;
        h19->magic = storage::kSettingsMagic;
        h19->format = storage::kSettingsFormat;
        h19->headerSize = sizeof(storage::FileHeader);
        h19->size = at19 + b19;
        h19->sequence = 9;
        h19->checksum = storage::checksum(file + storage::kChecksumFrom, h19->size - storage::kChecksumFrom);
        host::card::put(kFileA, file, h19->size);
    }
    storage::noticeClear();
    u8* blk19 = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(blk19)->force));
    CHECK_EQ(0, static_cast<int>(main::settings().fighterKits.startHoldingItem));
    main::settings().fighterKits.bowserFireball = main::kBowserFireAlwaysReady;
    main::settings().fighterKits.charizardGlide = main::kMechAlways;
    main::settings().fighterKits.icNanaState = main::kIcNanaAutoRevive;
    main::settings().fighterKits.gnwBucketPower = main::kGnwPowerMax60;
    main::settings().fighterKits.startHoldingItem = 1;
    main::settings().recording.respawnAutoDrop = 1;
    main::settings().recording.savestateRng = main::kSavestateRngFresh;
    closeMenu();
    REQUIRE(host::card::has(kFileB));
    CHECK_EQ(22, static_cast<int>(reinterpret_cast<const storage::SettingsHead*>(
                                      host::card::data(kFileB) + sizeof(storage::FileHeader))
                                      ->areaCount));
    storage::detach();
    boot();
    // Fighter Kits are session-only (never persist across cold boot), while
    // Respawn Auto-Drop and Savestate RNG persist cleanly to SD!
    CHECK_EQ(static_cast<int>(main::kBowserFireDefault), static_cast<int>(main::settings().fighterKits.bowserFireball));
    CHECK_EQ(static_cast<int>(main::kMechDefault), static_cast<int>(main::settings().fighterKits.charizardGlide));
    CHECK_EQ(static_cast<int>(main::kIcNanaDefault), static_cast<int>(main::settings().fighterKits.icNanaState));
    CHECK_EQ(static_cast<int>(main::kGnwPowerDefault), static_cast<int>(main::settings().fighterKits.gnwBucketPower));
    CHECK_EQ(0, static_cast<int>(main::settings().fighterKits.startHoldingItem));
    CHECK_EQ(1, static_cast<int>(main::settings().recording.respawnAutoDrop));
    CHECK_EQ(static_cast<int>(main::kSavestateRngFresh), static_cast<int>(main::settings().recording.savestateRng));
    storage::detach();

    // Pre-Commit-3 Quick Setup partial save (kAreaOsd.used == 30) also loads silently.
    host::card::reset();
    REQUIRE(menu::quickSetup::patchQuickSetupAreasInFile(NULL, 0, qd, file, sizeof(file), 9, sz));
    {
        storage::SettingsHead* hdq = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
        storage::AreaEntry* tblq =
            reinterpret_cast<storage::AreaEntry*>(file + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
        for (u16 k = 0; k < hdq->areaCount; k++)
        {
            if (tblq[k].id == storage::kAreaOsd)
            {
                tblq[k].used = static_cast<u8>(offsetof(main::OsdSettings, colorblindMode));
            }
        }
        storage::FileHeader* hq = reinterpret_cast<storage::FileHeader*>(file);
        hq->checksum = storage::checksum(file + storage::kChecksumFrom, hq->size - storage::kChecksumFrom);
        host::card::put(kFileA, file, sz);
    }
    storage::noticeClear();
    u8* blkQ = boot();
    CHECK(!storage::noticeActive());
    CHECK_EQ(1, static_cast<int>(storage::blockState(blkQ)->force));
    storage::detach();

    // Replacing kAreaOsd with kAreaCpu (outside {General, Display, Osd}) triggers the partial-file notice.
    host::card::reset();
    Settings custom;
    choose(custom);
    memset(file, 0, sizeof(file));
    storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(file);
    storage::SettingsHead* head = reinterpret_cast<storage::SettingsHead*>(file + sizeof(storage::FileHeader));
    u32 at = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
    u16 ac = 0;
    u32 body = storage::writeAreas(file + at, sizeof(file) - at, at, reinterpret_cast<const u8*>(&custom),
                                   storage::areaBit(storage::kAreaGeneral) | storage::areaBit(storage::kAreaDisplay)
                                       | storage::areaBit(storage::kAreaCpu),
                                   ac);
    REQUIRE(body > 0 && ac == 3);
    head->areaCount = ac;
    head->layout = main::kSettingsVersion;
    h->magic = storage::kSettingsMagic;
    h->format = storage::kSettingsFormat;
    h->headerSize = sizeof(storage::FileHeader);
    h->size = at + body;
    h->sequence = 6;
    h->checksum = storage::checksum(file + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
    host::card::put(kFileA, file, h->size);

    storage::noticeClear();
    boot();
    CHECK(storage::noticeActive());
    storage::detach();
}

// Future-format settings files can legitimately exceed kSettingsFileCap:
// preserve kNewer and h->sequence so callers never misclassify them as
// corrupt or clobber the SD slot with an older schema.
TEST(settings_file, oversized_newer_format_preserves_sequence_and_never_clobbers)
{
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u32 origSize = host::card::size(kFileA);
    u8 older[1024];
    REQUIRE(origSize <= sizeof(older));
    header(kFileA)->sequence = 10;
    reseal(kFileA);
    memcpy(older, host::card::data(kFileA), origSize);

    // Build an oversized future-format file (larger than kSettingsFileCap).
    enum { kBigSize = storage::kSettingsFileCap + 128 };
    u8 big[kBigSize];
    memset(big, 0x5A, sizeof(big));
    storage::FileHeader* bh = reinterpret_cast<storage::FileHeader*>(big);
    memset(bh, 0, sizeof(storage::FileHeader));
    bh->magic = storage::kSettingsMagic;
    bh->format = storage::kSettingsFormat + 1;
    bh->headerSize = sizeof(storage::FileHeader);
    bh->size = kBigSize;
    bh->sequence = 42;
    bh->checksum = storage::checksum(big + storage::kChecksumFrom, kBigSize - storage::kChecksumFrom);

    // 1. Lone oversized future-format file in slot A: kNewer + sequence 42, read-only.
    host::card::reset();
    host::card::put(kFileA, big, kBigSize);
    u8* block = boot();
    CHECK_LOG("storage: settings files: a made by a newer version (42), b file not found (0)");
    CHECK_LOG("storage: notice: Lab settings are from a newer version: not used");
    CHECK_EQ(42u, storage::blockState(block)->sequence);
    CHECK_EQ(1, static_cast<int>(storage::blockState(block)->newerOnCard));
    CHECK_SETTINGS(defaults, main::settings());
    int writes = host::card::writes();
    main::settings().general.diDisplay = 1;
    closeMenu();
    storage::settingsReset();
    closeMenu();
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kFileB));
    CHECK_EQ(static_cast<u32>(kBigSize), host::card::size(kFileA));
    CHECK(memcmp(big, host::card::data(kFileA), kBigSize) == 0);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    storage::detach();

    // 2. Dual-slot downgrade: valid current-format slot A (seq 10) + oversized newer slot B (seq 11).
    bh->sequence = 11;
    bh->checksum = storage::checksum(big + storage::kChecksumFrom, kBigSize - storage::kChecksumFrom);
    host::card::reset();
    host::card::put(kFileA, older, origSize);
    host::card::put(kFileB, big, kBigSize);
    block = boot();
    CHECK_LOG("storage: settings files: a done (10), b made by a newer version (11)");
    CHECK_LOG("storage: notice: Lab settings are from a newer version: not used");
    CHECK_EQ(11u, storage::blockState(block)->sequence);
    CHECK_EQ(1, static_cast<int>(storage::blockState(block)->newerOnCard));
    CHECK_SETTINGS(defaults, main::settings());
    writes = host::card::writes();
    main::settings().general.diDisplay = 1;
    closeMenu();
    CHECK_EQ(writes, host::card::writes());
    CHECK(memcmp(older, host::card::data(kFileA), origSize) == 0);
    CHECK(memcmp(big, host::card::data(kFileB), kBigSize) == 0);
    storage::detach();

    // 3. Truncated oversized future-format slot B (on-disk length < header size) is still kCorrupt.
    bh->sequence = 12;
    host::card::reset();
    host::card::put(kFileA, older, origSize);
    host::card::put(kFileB, big, 64);
    block = boot();
    CHECK_LOG("storage: settings files: a done (10), b the file is damaged (0)");
    CHECK_EQ(10u, storage::blockState(block)->sequence);
    CHECK_EQ(0, static_cast<int>(storage::blockState(block)->newerOnCard));
    CHECK_SETTINGS(afterReboot(chosen, defaults), main::settings());
    storage::detach();

    // 4. Future-format file with size < sizeof(FileHeader) still returns kCorrupt.
    u8 tiny[64];
    memset(tiny, 0, sizeof(tiny));
    storage::FileHeader* th = reinterpret_cast<storage::FileHeader*>(tiny);
    th->magic = storage::kSettingsMagic;
    th->format = storage::kSettingsFormat + 1;
    th->headerSize = sizeof(storage::FileHeader);
    th->size = sizeof(storage::FileHeader) - 4;
    th->sequence = 99;
    host::card::reset();
    host::card::put(kFileA, tiny, sizeof(tiny));
    block = boot();
    CHECK_LOG("storage: settings files: a the file is damaged (0), b file not found (0)");
    CHECK_LOG("storage: notice: Lab settings file damaged: defaults used");
    CHECK_EQ(0u, storage::blockState(block)->sequence);
    CHECK_EQ(0, static_cast<int>(storage::blockState(block)->newerOnCard));
    storage::detach();
}

// Bests and Quick Setup readers also preserve kNewer + sequence when a
// future-format file exceeds their local buffer cap, preventing SD clobber.
TEST(settings_file, bests_and_osd_quick_oversized_newer_format_preserves_sequence_and_never_clobbers)
{
    // ---- Part A: bests_file.cpp (kCap == 4096) ----
    const char kBestsA[] = "bests-a.bin";
    const char kBestsB[] = "bests-b.bin";
    const u32 kBestsMagic = 0x544D4246;
    enum { kBigBestsSize = 4224 };

    menu::bests::detach();
    host::card::reset();
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* s = menu::attachSession(block);
    s->best[7] = 6;
    menu::attachSession(block);
    for (int i = 0; i < 4; i++)
    {
        menu::bests::update();
    }
    menu::bests::detach();
    REQUIRE(host::card::has(kBestsA));
    header(kBestsA)->sequence = 10;
    reseal(kBestsA);
    u32 origBestsSz = host::card::size(kBestsA);
    u8 olderBests[4096];
    REQUIRE(origBestsSz <= sizeof(olderBests));
    memcpy(olderBests, host::card::data(kBestsA), origBestsSz);

    u8 bigBests[kBigBestsSize];
    memset(bigBests, 0x33, sizeof(bigBests));
    storage::FileHeader* bbh = reinterpret_cast<storage::FileHeader*>(bigBests);
    memset(bbh, 0, sizeof(storage::FileHeader));
    bbh->magic = kBestsMagic;
    bbh->format = 3;
    bbh->headerSize = sizeof(storage::FileHeader);
    bbh->size = kBigBestsSize;
    bbh->sequence = 11;
    bbh->checksum = storage::checksum(bigBests + storage::kChecksumFrom, kBigBestsSize - storage::kChecksumFrom);

    // Dual-slot downgrade: valid format-2 bests-a (seq 10) + oversized format-3 bests-b (seq 11).
    host::card::put(kBestsB, bigBests, kBigBestsSize);
    host::log::clear();
    memset(block, 0, iface::kSettingsBlockSize);
    s = menu::attachSession(block);
    CHECK_LOG("bests: files: a done (10), b made by a newer version (11)");
    CHECK_EQ(11u, s->cardSequence);
    CHECK_EQ(1, static_cast<int>(s->cardNewer));
    CHECK_EQ(0, s->best[7]);
    int writes = host::card::writes();
    s->best[7] = 25;
    menu::attachSession(block);
    for (int i = 0; i < 4; i++)
    {
        menu::bests::update();
    }
    menu::bests::detach();
    CHECK_EQ(writes, host::card::writes());
    CHECK_LOG("bests: not saved: newer format on the card");
    CHECK(memcmp(olderBests, host::card::data(kBestsA), origBestsSz) == 0);
    CHECK(memcmp(bigBests, host::card::data(kBestsB), kBigBestsSize) == 0);

    // Lone oversized future-format bests-a (seq 25): preserved, never clobbered.
    bbh->sequence = 25;
    bbh->checksum = storage::checksum(bigBests + storage::kChecksumFrom, kBigBestsSize - storage::kChecksumFrom);
    host::card::reset();
    host::card::put(kBestsA, bigBests, kBigBestsSize);
    host::log::clear();
    memset(block, 0, iface::kSettingsBlockSize);
    s = menu::attachSession(block);
    CHECK_LOG("bests: files: a made by a newer version (25), b file not found (0)");
    CHECK_EQ(25u, s->cardSequence);
    CHECK_EQ(1, static_cast<int>(s->cardNewer));
    writes = host::card::writes();
    s->best[7] = 12;
    menu::attachSession(block);
    for (int i = 0; i < 4; i++)
    {
        menu::bests::update();
    }
    menu::bests::detach();
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kBestsB));
    CHECK(memcmp(bigBests, host::card::data(kBestsA), kBigBestsSize) == 0);

    // Future-format bests with size < sizeof(FileHeader) still returns kCorrupt.
    bbh->size = sizeof(storage::FileHeader) - 4;
    host::card::reset();
    host::card::put(kBestsA, bigBests, 64);
    host::log::clear();
    memset(block, 0, iface::kSettingsBlockSize);
    s = menu::attachSession(block);
    CHECK_LOG("bests: files: a the file is damaged (0), b file not found (0)");
    CHECK_EQ(0u, s->cardSequence);
    CHECK_EQ(0, static_cast<int>(s->cardNewer));
    menu::bests::detach();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));

    // ---- Part B: osd_quick.cpp (kSettingsFileCap == 1024) ----
    Settings defaults, chosen;
    saveChosen(defaults, chosen);
    storage::detach();
    u32 origSetSz = host::card::size(kFileA);
    u8 olderSet[1024];
    REQUIRE(origSetSz <= sizeof(olderSet));
    header(kFileA)->sequence = 10;
    reseal(kFileA);
    memcpy(olderSet, host::card::data(kFileA), origSetSz);

    enum { kBigSetSize = storage::kSettingsFileCap + 128 };
    u8 bigSet[kBigSetSize];
    memset(bigSet, 0x6C, sizeof(bigSet));
    storage::FileHeader* qh = reinterpret_cast<storage::FileHeader*>(bigSet);
    memset(qh, 0, sizeof(storage::FileHeader));
    qh->magic = storage::kSettingsMagic;
    qh->format = storage::kSettingsFormat + 1;
    qh->headerSize = sizeof(storage::FileHeader);
    qh->size = kBigSetSize;
    qh->sequence = 11;
    qh->checksum = storage::checksum(bigSet + storage::kChecksumFrom, kBigSetSize - storage::kChecksumFrom);

    // Dual-slot downgrade: valid slot A (seq 10) + oversized newer slot B (seq 11).
    host::card::reset();
    host::card::put(kFileA, olderSet, origSetSz);
    host::card::put(kFileB, bigSet, kBigSetSize);
    memset(block, 0, iface::kSettingsBlockSize);
    menu::quickSetup::attach();
    menu::quickSetup::open(0, gfPadType::GCC);
    REQUIRE(menu::quickSetup::isOpen());
    writes = host::card::writes();
    // Attempt to adjust row 0 (OSD Preset) and exit with B: must stay read-only and never write.
    menu::quickSetup::Input pressLeft = {game::kPadDLeft, game::kPadDLeft, 0, 0, static_cast<u32>(gfPadType::GCC)};
    menu::quickSetup::Input pressB = {game::kPadB, game::kPadB, 0, 0, static_cast<u32>(gfPadType::GCC)};
    menu::quickSetup::step(0, pressLeft);
    menu::quickSetup::step(0, pressB);
    for (int i = 0; i < 4; i++)
    {
        menu::quickSetup::update();
    }
    menu::quickSetup::detach();
    CHECK(!menu::quickSetup::isOpen());
    CHECK_EQ(writes, host::card::writes());
    CHECK(memcmp(olderSet, host::card::data(kFileA), origSetSz) == 0);
    CHECK(memcmp(bigSet, host::card::data(kFileB), kBigSetSize) == 0);

    // Lone oversized future-format slot A (seq 30): Quick Setup stays read-only and never writes slot B.
    qh->sequence = 30;
    qh->checksum = storage::checksum(bigSet + storage::kChecksumFrom, kBigSetSize - storage::kChecksumFrom);
    host::card::reset();
    host::card::put(kFileA, bigSet, kBigSetSize);
    memset(block, 0, iface::kSettingsBlockSize);
    menu::quickSetup::attach();
    menu::quickSetup::open(0, gfPadType::GCC);
    writes = host::card::writes();
    menu::quickSetup::Input pressRight = {game::kPadDRight, game::kPadDRight, 0, 0, static_cast<u32>(gfPadType::GCC)};
    menu::quickSetup::step(0, pressRight);
    menu::quickSetup::step(0, pressB);
    for (int i = 0; i < 4; i++)
    {
        menu::quickSetup::update();
    }
    menu::quickSetup::detach();
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kFileB));
    CHECK(memcmp(bigSet, host::card::data(kFileA), kBigSetSize) == 0);

    // Truncated oversized future-format slot B paired with valid slot A (seq 10) is kCorrupt,
    // so Quick Setup falls back to slot A and saves edits to slot B as seq 11.
    qh->sequence = 12;
    host::card::reset();
    host::card::put(kFileA, olderSet, origSetSz);
    host::card::put(kFileB, bigSet, 64);
    memset(block, 0, iface::kSettingsBlockSize);
    menu::quickSetup::attach();
    menu::quickSetup::open(0, gfPadType::GCC);
    writes = host::card::writes();
    menu::quickSetup::step(0, pressRight);
    menu::quickSetup::step(0, pressB);
    for (int i = 0; i < 4; i++)
    {
        menu::quickSetup::update();
    }
    menu::quickSetup::detach();
    CHECK_EQ(writes + 1, host::card::writes());
    CHECK_EQ(11u, header(kFileB)->sequence);
    CHECK_EQ(storage::kSettingsFormat, header(kFileB)->format);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
}

// If a second edit queues s_again while a save is already in flight and the
// player immediately exits the match, settingsDetach() finishes the in-flight
// save and synchronously flushes the pending s_again edit, while respecting
// DMA timeout / stale-job safety and always clearing s_again on detach.
TEST(settings_file, detach_flushes_pending_second_save_and_handles_timeout)
{
    // 1. In-flight kFolder + rapid edit (s_again) + immediate detach().
    boot();
    host::card::setDelay(5);
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed(); // starts kFolder for save 1
    frames(1);                     // still in kFolder
    CHECK_EQ(0, host::card::fileCount());
    main::settings().general.ledgeMaxFrames = 40;
    storage::settingsMenuClosed(); // queues s_again
    storage::detach();
    REQUIRE(host::card::has(kFileA) && host::card::has(kFileB));
    CHECK_EQ(1u, header(kFileA)->sequence);
    CHECK_EQ(2u, header(kFileB)->sequence);
    CHECK_EQ(storage::kOk, storage::checkHeader(host::card::data(kFileA), header(kFileA)->size, storage::kSettingsMagic,
                                                storage::kSettingsFormat, true));
    CHECK_EQ(storage::kOk, storage::checkHeader(host::card::data(kFileB), header(kFileB)->size, storage::kSettingsMagic,
                                                storage::kSettingsFormat, true));

    host::card::setDelay(0);
    boot();
    CHECK_EQ(1, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(40, static_cast<int>(main::settings().general.ledgeMaxFrames));
    storage::detach();

    // 2. In-flight kWrite + rapid edit (s_again) + immediate detach().
    host::card::reset();
    boot();
    host::card::setDelay(3);
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed();
    frames(4); // folder completes on poll 4 and starts kWrite
    CHECK_EQ(1, host::card::writes());
    CHECK_EQ(0, host::card::fileCount());
    main::settings().general.ledgePanel = 0;
    storage::settingsMenuClosed(); // queues s_again while in kWrite
    storage::detach();
    REQUIRE(host::card::has(kFileA) && host::card::has(kFileB));
    CHECK_EQ(1u, header(kFileA)->sequence);
    CHECK_EQ(2u, header(kFileB)->sequence);

    host::card::setDelay(0);
    boot();
    CHECK_EQ(1, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(0, static_cast<int>(main::settings().general.ledgePanel));
    storage::detach();

    // 3. Second close with no effective change after save 1 skips redundant write.
    host::card::reset();
    boot();
    host::card::setDelay(5);
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed();
    frames(1);
    storage::settingsMenuClosed(); // queues s_again with identical settings
    storage::detach();
    REQUIRE(host::card::has(kFileA));
    CHECK(!host::card::has(kFileB));
    CHECK_EQ(1, host::card::writes());

    // 4. DMA timeout (kBusy) during detach with s_again queued must NOT start
    //    a second overlapping write or leak stale s_again into the next match.
    host::card::reset();
    u8* block = boot();
    host::card::setDelay(3001); // kWaitMs (3000) polls 3001 times -> kBusy with 0 polls left
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed(); // starts kFolder
    main::settings().general.ledgeMaxFrames = 42;
    storage::settingsMenuClosed(); // queues s_again
    int writesBefore = host::card::writes();
    host::log::clear();
    storage::detach();
    CHECK_LOG("storage: settings write finished at detach: busy");
    CHECK_EQ(writesBefore, host::card::writes());
    CHECK(!host::card::has(kFileA) && !host::card::has(kFileB));

    // Re-attach without closing menu: draining the stale job must NOT trigger
    // a write from the cleared s_again flag.
    host::card::setDelay(0);
    storage::attach(block);
    frames(4);
    CHECK_EQ(writesBefore, host::card::writes());
    CHECK(!host::card::has(kFileA) && !host::card::has(kFileB));
    storage::detach();

    // 5. Pending s_again while s_phase == kIdle (blocked by s_jobStale), then
    //    the stale job finishes at detach: flushes cleanly!
    host::card::reset();
    block = boot();
    host::card::setDelay(3001);
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed(); // starts kFolder
    storage::detach();             // times out -> s_jobStale = true, 0 polls left on folder job
    host::card::setDelay(0);
    storage::attach(block); // s_jobStale = true, s_phase = kIdle, s_state->magic intact
    main::settings().general.ledgeMaxFrames = 46;
    writesBefore = host::card::writes();
    storage::settingsMenuClosed(); // startSave() sees s_jobStale -> sets s_again = true, s_phase stays kIdle
    CHECK_EQ(writesBefore, host::card::writes());
    storage::detach(); // drains stale folder job (0 polls left), then flushes pending s_again save!
    REQUIRE(host::card::has(kFileA));
    CHECK_EQ(1u, header(kFileA)->sequence);
    boot();
    CHECK_EQ(1, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(46, static_cast<int>(main::settings().general.ledgeMaxFrames));
    storage::detach();
}

// Deterministic adversarial host fuzzing across settings_file, bests_file,
// osd_quick, and recording_file/browser: zero-byte, 1..31-byte truncated,
// random garbage, oversized (> cap) current and future v99, malformed AreaEntry
// tables (overlapping/out-of-bounds/count=0xFFFF), and mismatched CRCs.
TEST(storage_fuzz, hostile_sd_fuzz_settings_bests_quick_and_recording)
{
    // Simple deterministic PRNG (xorshift32) so failures are 100% reproducible.
    struct Rng {
        u32 s;
        u32 next()
        {
            u32 x = s;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            s = x;
            return x;
        }
        void fill(u8* dst, u32 n)
        {
            for (u32 i = 0; i < n; i++)
            {
                dst[i] = static_cast<u8>(next() & 0xFFu);
            }
        }
    } rng = {0x9E3779B9u};

    static u8 buf[2048];
    const char* kBestsA = "bests-a.bin";
    const char* kBestsB = "bests-b.bin";
    u8 block[iface::kSettingsBlockSize];

    // 1. Zero-byte and 1..31 byte truncated files in settings-a/b and bests-a/b.
    const u32 truncSizes[] = {0u, 1u, 4u, 15u, 16u, 23u, 31u, 32u, 39u};
    for (u32 i = 0; i < sizeof(truncSizes) / sizeof(truncSizes[0]); i++)
    {
        u32 sz = truncSizes[i];
        rng.fill(buf, sz);
        host::card::reset();
        host::card::put(kFileA, buf, sz);
        host::card::put(kFileB, buf, sz > 0 ? sz - 1 : 0);
        host::card::put(kBestsA, buf, sz);
        host::card::put(kBestsB, buf, sz > 0 ? sz - 1 : 0);

        boot();
        CHECK_EQ(1, static_cast<int>(main::settings().general.moveStaling));
        // Mutating a persisted setting after corrupt/truncated boot must cleanly re-save!
        main::settings().general.diDisplay = 1;
        storage::settingsMenuClosed();
        frames(8);
        storage::detach();
        CHECK(host::card::has(kFileA) || host::card::has(kFileB));

        memset(block, 0, sizeof(block));
        drills::Session* s = menu::attachSession(block);
        REQUIRE(s != NULL);
        CHECK_EQ(0, static_cast<int>(s->cardNewer));
        menu::bests::detach();
        menu::attachSession(NULL);

        memset(block, 0, sizeof(block));
        menu::quickSetup::attach();
        menu::quickSetup::open(0, gfPadType::GCC);
        menu::quickSetup::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    }

    // 2. 32 random-garbage payloads of varied lengths (32..2048 B) across settings, bests, and osdQuick.
    for (int trial = 0; trial < 32; trial++)
    {
        u32 sz = 32u + (rng.next() % 1984u);
        rng.fill(buf, sz);
        // On half the trials, stamp valid magic + valid checksum over garbage body to exercise parser bounds!
        if ((trial & 1) != 0 && sz >= 64u)
        {
            storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(buf);
            h->magic = (trial & 2) ? storage::kSettingsMagic : 0x544D4246u;
            h->format = (trial % 6 == 1) ? 99u : 1u;
            h->headerSize = sizeof(storage::FileHeader);
            h->size = sz;
            h->sequence = static_cast<u32>(trial + 1);
            h->checksum = storage::checksum(buf + storage::kChecksumFrom, sz - storage::kChecksumFrom);
        }
        host::card::reset();
        host::card::put(kFileA, buf, sz);
        host::card::put(kBestsA, buf, sz);
        boot();
        storage::detach();

        memset(block, 0, sizeof(block));
        menu::attachSession(block);
        menu::bests::detach();
        menu::attachSession(NULL);

        memset(block, 0, sizeof(block));
        menu::quickSetup::attach();
        menu::quickSetup::open(0, gfPadType::GCC);
        menu::quickSetup::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    }

    // 3. Malformed AreaEntry tables (count = 0xFFFF, offset = 0xFFFFFFFF, overflow used, misaligned).
    struct BadAreaCase {
        u16 areaCount;
        u8 id;
        u16 used;
        u32 offset;
    };
    const BadAreaCase badCases[] = {
        {0xFFFFu, 1u, 15u, 48u},
        {1u, 1u, 15u, 0xFFFFFFFFu},
        {1u, 1u, 0xFFFFu, 48u},
        {1u, 1u, 15u, 85u}, // 85 + 15 = 100 > size (96)
        {1u, 1u, 1u, 96u},  // past end of file (96)
        {storage::kMaxAreas + 1, 1u, 15u, 48u},
    };
    for (u32 c = 0; c < sizeof(badCases) / sizeof(badCases[0]); c++)
    {
        memset(buf, 0, 128);
        storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(buf);
        h->magic = storage::kSettingsMagic;
        h->format = storage::kSettingsFormat;
        h->headerSize = sizeof(storage::FileHeader);
        h->size = 96u;
        h->sequence = 1u;
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(buf + sizeof(storage::FileHeader));
        sh->areaCount = badCases[c].areaCount;
        sh->layout = main::kSettingsVersion;
        storage::AreaEntry* ae = reinterpret_cast<storage::AreaEntry*>(buf + sizeof(storage::FileHeader)
                                                                       + sizeof(storage::SettingsHead));
        ae->id = badCases[c].id;
        ae->generation = 1u;
        ae->used = badCases[c].used;
        ae->offset = badCases[c].offset;
        h->checksum = storage::checksum(buf + storage::kChecksumFrom, h->size - storage::kChecksumFrom);

        host::card::reset();
        host::card::put(kFileA, buf, 96u);
        boot();
        CHECK_EQ(1, static_cast<int>(main::settings().general.moveStaling));
        storage::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    }

    // 4. Future v99 settings (both oversized > cap AND layout=99) are NEVER clobbered by save or Quick Setup.
    enum { kBigV99 = storage::kSettingsFileCap + 256 };
    u8 bigV99[kBigV99];
    rng.fill(bigV99, kBigV99);
    storage::FileHeader* vh = reinterpret_cast<storage::FileHeader*>(bigV99);
    memset(vh, 0, sizeof(storage::FileHeader));
    vh->magic = storage::kSettingsMagic;
    vh->format = 99u;
    vh->headerSize = sizeof(storage::FileHeader);
    vh->size = kBigV99;
    vh->sequence = 50u;
    vh->checksum = storage::checksum(bigV99 + storage::kChecksumFrom, kBigV99 - storage::kChecksumFrom);

    host::card::reset();
    host::card::put(kFileA, bigV99, kBigV99);
    boot();
    int writesBefore = host::card::writes();
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed();
    frames(8);
    storage::detach();
    CHECK_EQ(writesBefore, host::card::writes());
    CHECK(!host::card::has(kFileB));
    CHECK(memcmp(bigV99, host::card::data(kFileA), kBigV99) == 0);

    // 5. Hostile .tmr recordings in the browser (zero-byte, truncated, random garbage, bad CRC, v99, oversized).
    host::card::reset();
    host::card::put("00-zero.tmr", buf, 0u);
    rng.fill(buf, 24u);
    host::card::put("01-trunc.tmr", buf, 24u);
    rng.fill(buf, 256u);
    host::card::put("02-garbage.tmr", buf, 256u);
    // Valid-magic future v99 recording header (>= kRecordingMinBytes).
    enum { kTmrBufLen = 256 };
    TM_STATIC_ASSERT(static_cast<u32>(kTmrBufLen) >= static_cast<u32>(storage::kRecordingMinBytes), tm_fuzz_tmr_min_len);
    memset(buf, 0, kTmrBufLen);
    storage::FileHeader* rh = reinterpret_cast<storage::FileHeader*>(buf);
    rh->magic = storage::kRecordingMagic;
    rh->format = 99u;
    rh->headerSize = sizeof(storage::FileHeader);
    rh->size = kTmrBufLen;
    rh->checksum = storage::checksum(buf + storage::kChecksumFrom, kTmrBufLen - storage::kChecksumFrom);
    host::card::put("03-v99.tmr", buf, kTmrBufLen);
    // Mismatched CRC current-format recording (>= kRecordingMinBytes so CRC check is reached).
    rh->format = storage::kRecordingFormat;
    rh->checksum = storage::checksum(buf + storage::kChecksumFrom, kTmrBufLen - storage::kChecksumFrom) ^ 0x12345678u;
    host::card::put("04-badcrc.tmr", buf, kTmrBufLen);
    // Oversized recording claiming size past the card file length / recording buffer.
    static u8 bigTmr[160 * 1024];
    rng.fill(bigTmr, sizeof(bigTmr));
    storage::FileHeader* bh = reinterpret_cast<storage::FileHeader*>(bigTmr);
    memset(bh, 0, sizeof(storage::FileHeader));
    bh->magic = storage::kRecordingMagic;
    bh->format = storage::kRecordingFormat;
    bh->headerSize = sizeof(storage::FileHeader);
    bh->size = sizeof(bigTmr);
    bh->checksum = storage::checksum(bigTmr + storage::kChecksumFrom, sizeof(bigTmr) - storage::kChecksumFrom);
    host::card::put("05-oversized.tmr", bigTmr, sizeof(bigTmr));

    menu::setupBrowser::attach();
    menu::setupBrowser::open(0, gfPadType::GCC);
    for (int f = 0; f < 40; f++)
    {
        menu::setupBrowser::update();
    }
    menu::setupBrowser::detach();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
}

TEST(storage_fuzz, recording_import_and_bests_valid_crc_hostile_payloads)
{
    struct Lcg {
        u32 s;
        u32 next()
        {
            s = s * 1664525u + 1013904223u;
            return s;
        }
        void fill(u8* p, u32 n)
        {
            for (u32 i = 0; i < n; i++)
            {
                p[i] = static_cast<u8>(next() >> 24);
            }
        }
    };
    Lcg rng = {0x9E3779B9u};

    // 1. Valid-CRC hostile .tmr files fed straight into the match-side importer
    // (recordingAttach -> recordingUpdate -> applyImport -> recordingDetach).
    static u8 tmr[1024];
    for (int iter = 0; iter < 80; iter++)
    {
        u32 len = storage::kRecordingMinBytes + (rng.next() % (sizeof(tmr) - storage::kRecordingMinBytes));
        rng.fill(tmr, len);
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(tmr);
        memset(fh, 0, sizeof(storage::FileHeader));
        fh->magic = storage::kRecordingMagic;
        fh->format = storage::kRecordingFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = len;
        fh->checksum = storage::checksum(tmr + storage::kChecksumFrom, len - storage::kChecksumFrom);

        host::card::reset();
        host::card::put("fuzz.tmr", tmr, len);
        u8* blk = boot();
        storage::Handoff* ho = storage::blockHandoff(blk);
        memset(ho, 0, sizeof(*ho));
        ho->magic = storage::kHandoffMagic;
        memcpy(ho->name, "fuzz.tmr", 9);
        ho->size = len;
        storage::recordingAttach(blk);
        for (int f = 0; f < 6; f++)
        {
            storage::recordingUpdate();
        }
        storage::recordingDetach();
        storage::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::FighterTechqniq));
        host::mem::clearArena();
    }

    // 2. Valid-CRC hostile v1 and v2 bests-a.bin / bests-b.bin payloads (including
    // overflowing slotCount * fighterCount and future format 99).
    static u8 bf[4096];
    for (int iter = 0; iter < 80; iter++)
    {
        u32 len = 40u + (rng.next() % (sizeof(bf) - 40u));
        rng.fill(bf, len);
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(bf);
        memset(fh, 0, sizeof(storage::FileHeader));
        fh->magic = 0x544D4246u; // "TMBF"
        fh->format = static_cast<u16>((iter % 3 == 0) ? 1u : ((iter % 3 == 1) ? 2u : 99u));
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = len;
        fh->sequence = static_cast<u32>(iter + 1);
        if ((iter & 7) == 0 && len >= 40u)
        {
            // Explicitly exercise huge slotCount / fighterCount overflow bounds.
            u16* h16 = reinterpret_cast<u16*>(bf + sizeof(storage::FileHeader));
            h16[0] = 0xFFFFu;
            h16[2] = 0xFFFFu;
        }
        fh->checksum = storage::checksum(bf + storage::kChecksumFrom, len - storage::kChecksumFrom);

        host::card::reset();
        host::card::put("bests-a.bin", bf, len);
        drills::Session sess;
        memset(&sess, 0, sizeof(sess));
        menu::bests::load(sess);
        menu::bests::detach();
        CHECK(sess.cardSlot <= 1);
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    }
}

TEST(recording_file, v2_high_slots_rle_roundtrip_and_corrupt_rejection)
{
    host::fakes::reset();
    host::card::reset();
    u8* blk = boot();
    REQUIRE(slots() != NULL);

    // Populate HMN slot 10 (index 9, constant runs -> compresses heavily via RLE)
    // and CPU slot 12 (index 11, mixed runs), plus slot 1 (index 0).
    record::Slot* hmn0 = record::slotAt(0, 0);
    record::Slot* hmn9 = record::slotAt(0, 9);
    record::Slot* cpu11 = record::slotAt(1, 11);
    REQUIRE(hmn0 != NULL && hmn9 != NULL && cpu11 != NULL);

    record::Input holdA;
    memset(&holdA, 0, sizeof(holdA));
    holdA.buttons = 0x0100;
    holdA.x = 0.75f;
    holdA.y = -0.25f;
    record::Input holdB = holdA;
    holdB.buttons = 0x0200;
    holdB.cx = -0.5f;
    for (int t = 0; t < 180; t++)
    {
        record::slotWrite(*hmn9, t, t < 90 ? holdA : holdB);
    }
    for (int t = 10; t < 55; t++)
    {
        record::slotWrite(*cpu11, t, (t % 15 < 7) ? holdA : holdB);
    }
    fill(*hmn0, 0, 12);

    host::fakes::Recording& r = host::fakes::recording();
    r.positions = true;
    r.who.hmn = 0;
    r.who.cpu = 1;
    record::LitePlacement p0 = {-15.0f, 0.0f, 0.0f, 1.0f, 22.0f, 45.0f, true};
    record::LitePlacement p1 = {25.0f, 5.0f, 0.0f, -1.0f, 64.0f, 0.0f, false};
    r.place[0] = p0;
    r.place[1] = p1;
    host::fakes::setPlayer(0, 0x00, 0, 1, 2);
    host::fakes::setPlayer(1, 0x07, 1, 0, 1);
    host::fakes::setStage(0x02);
    host::mem::setWord(0x8053EFB8u, 0u);

    Settings& s = main::settings();
    s.recording.hmnSlot = 10;
    s.recording.cpuSlot = 12;
    s.recording.hmnChance[0] = 30;
    s.recording.hmnChanceExt[3] = 70; // Slot 10
    s.recording.cpuChanceExt[5] = 100; // Slot 12

    const char kRecV2[] = "Mario-Fox-FD-0102-0304.tmr";
    storage::exportRecording(true);
    frames();
    REQUIRE(host::card::has(kRecV2));

    const u8* file = host::card::data(kRecV2);
    const storage::FileHeader* fh = reinterpret_cast<const storage::FileHeader*>(file);
    CHECK_EQ(storage::kRecordingMagic, fh->magic);
    CHECK_EQ(storage::kRecordingFormatV2, fh->format);
    CHECK_EQ(storage::kOk, storage::checkRecordingHeader(file, fh->size, true));
    // Raw size of 180 + 45 + 12 = 237 frames alone is 1896 B; RLE brings hmn9 (2 runs = 24 B) way down.
    CHECK(fh->size < 900u);

    const storage::RecordingInfo* info = reinterpret_cast<const storage::RecordingInfo*>(file + sizeof(storage::FileHeader));
    CHECK_EQ(static_cast<u8>(storage::kRecordingInfoFlagReplayMoment), info->reserved[0]);
    CHECK_EQ(0x01u, static_cast<unsigned>(info->hmnSlots));
    CHECK_EQ(0x02u, static_cast<unsigned>(info->hmnSlotsHi)); // bit (9 - 8) = 1
    CHECK_EQ(0x00u, static_cast<unsigned>(info->cpuSlots));
    CHECK_EQ(0x08u, static_cast<unsigned>(info->cpuSlotsHi)); // bit (11 - 8) = 3

    // Clear slots & settings, then import back and verify bit-exact recovery.
    record::slotClear(*hmn0);
    record::slotClear(*hmn9);
    record::slotClear(*cpu11);
    s.recording.hmnSlot = 1;
    s.recording.cpuSlot = 1;
    s.recording.hmnChanceExt[3] = 0;
    s.recording.cpuChanceExt[5] = 0;

    storage::Handoff* ho = storage::blockHandoff(blk);
    memset(ho, 0, sizeof(*ho));
    ho->magic = storage::kHandoffMagic;
    memcpy(ho->name, kRecV2, strlen(kRecV2) + 1);
    ho->size = fh->size;
    storage::recordingAttach(blk);
    frames();

    // Imported settings are active during the match...
    CHECK_EQ(2u, static_cast<unsigned>(main::settings().recording.hmnMode));
    CHECK_EQ(3u, static_cast<unsigned>(main::settings().recording.cpuMode));
    CHECK_EQ(1u, static_cast<unsigned>(main::settings().recording.autoRestore));

    CHECK_EQ(10u, static_cast<unsigned>(main::settings().recording.hmnSlot));
    CHECK_EQ(12u, static_cast<unsigned>(main::settings().recording.cpuSlot));
    CHECK_EQ(70u, static_cast<unsigned>(main::settings().recording.hmnChanceExt[3]));
    CHECK_EQ(100u, static_cast<unsigned>(main::settings().recording.cpuChanceExt[5]));
    // ...while SD save view projects pre-import Lab settings, and detach restores them!
    Settings sdView = main::settings();
    storage::recordingSavedView(sdView);
    CHECK_EQ(1u, static_cast<unsigned>(sdView.recording.hmnSlot));
    CHECK_EQ(1u, static_cast<unsigned>(sdView.recording.cpuSlot));
    CHECK_EQ(0u, static_cast<unsigned>(sdView.recording.hmnChanceExt[3]));
    CHECK_EQ(0u, static_cast<unsigned>(sdView.recording.cpuChanceExt[5]));
    storage::recordingDetach();
    CHECK_EQ(1u, static_cast<unsigned>(main::settings().recording.hmnSlot));
    CHECK_EQ(1u, static_cast<unsigned>(main::settings().recording.cpuSlot));
    CHECK_EQ(0u, static_cast<unsigned>(main::settings().recording.hmnChanceExt[3]));
    CHECK_EQ(0u, static_cast<unsigned>(main::settings().recording.cpuChanceExt[5]));
    CHECK_EQ(0u, static_cast<unsigned>(hmn9->start));
    CHECK_EQ(180u, static_cast<unsigned>(hmn9->end));
    record::Input got;
    REQUIRE(record::slotRead(*hmn9, 0, got));
    CHECK_EQ(holdA.buttons, got.buttons);
    CHECK_EQ(holdA.x, got.x);
    REQUIRE(record::slotRead(*hmn9, 179, got));
    CHECK_EQ(holdB.buttons, got.buttons);
    CHECK_EQ(holdB.cx, got.cx);
    CHECK_EQ(10u, static_cast<unsigned>(cpu11->start));
    CHECK_EQ(55u, static_cast<unsigned>(cpu11->end));

    // Corrupt v2 RLE rejection: downgrading format to v1 with RLE/high slots must fail import cleanly.
    u8 bad[4096];
    REQUIRE(fh->size <= sizeof(bad));
    memcpy(bad, file, fh->size);
    storage::FileHeader* bfh = reinterpret_cast<storage::FileHeader*>(bad);
    bfh->format = storage::kRecordingFormat; // v1 forbids RLE & index >= 6
    bfh->checksum = storage::checksum(bad + storage::kChecksumFrom, bfh->size - storage::kChecksumFrom);
    host::card::put("badv1.tmr", bad, bfh->size);
    record::slotClear(*hmn9);
    memset(ho, 0, sizeof(*ho));
    ho->magic = storage::kHandoffMagic;
    memcpy(ho->name, "badv1.tmr", 10);
    ho->size = bfh->size;
    storage::recordingAttach(blk);
    frames();
    storage::recordingDetach();
    CHECK(record::slotEmpty(*hmn9));

    storage::detach();
    record::storageFree();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
}

TEST(recording_file, export_and_import_coerce_record_modes_to_ready_playback_without_mutating_live)
{
    boot();
    REQUIRE(slots() != NULL);
    fill(*record::slotAt(1, 0), 0, 90);
    host::fakes::Recording& r = host::fakes::recording();
    r.positions = true;
    r.who.hmn = 0;
    r.who.cpu = 1;
    record::LitePlacement p0 = {-20.0f, 0.0f, 0.0f, 1.0f, 0.0f, 60.0f, true};
    record::LitePlacement p1 = {20.0f, 0.0f, 0.0f, -1.0f, 0.0f, 60.0f, true};
    r.place[0] = p0;
    r.place[1] = p1;
    host::fakes::setPlayer(0, 0x07, 0, 0, 0); // Fox
    host::fakes::setPlayer(1, 0x15, 1, 0, 0); // Falco
    host::fakes::setStage(0x02);              // FD

    // Live match is currently in Record mode with Off after-playback & empty CPU slot.
    Settings& s = main::settings();
    s.recording.hmnMode = 1; // Record
    s.recording.cpuMode = 2; // Record
    s.recording.cpuSlot = 5; // empty slot
    s.recording.loop = 0;
    s.recording.autoRestore = 0;
    s.cpu.options.control = 0; // Vanilla

    storage::exportRecording(false);
    frames();
    // Live match settings MUST NOT be mutated by export.
    CHECK_EQ(1u, static_cast<unsigned>(s.recording.hmnMode));
    CHECK_EQ(2u, static_cast<unsigned>(s.recording.cpuMode));
    CHECK_EQ(5u, static_cast<unsigned>(s.recording.cpuSlot));
    CHECK_EQ(0u, static_cast<unsigned>(s.recording.autoRestore));
    CHECK_EQ(0u, static_cast<unsigned>(s.cpu.options.control));

    const char kFile[] = "Fox-Falco-FD-0102-0304.tmr";
    REQUIRE(host::card::has(kFile));
    u32 sz = header(kFile)->size;
    storage::detach();

    // Import into a clean match -> CPU Playback + Slot 1 + Auto Restore + Lab control ready on frame 1.
    u8* blk = host::fakes::block();
    memset(blk, 0, iface::kSettingsBlockSize);
    main::loadSettings(blk);
    record::slotClear(*record::slotAt(1, 0));
    storage::Handoff* ho = storage::blockHandoff(blk);
    memset(ho, 0, sizeof(*ho));
    ho->magic = storage::kHandoffMagic;
    ho->size = sz;
    strcpy(ho->name, kFile);
    storage::attach(blk);
    frames();

    const Settings& after = main::settings();
    CHECK_EQ(0u, static_cast<unsigned>(after.recording.hmnMode));
    CHECK_EQ(3u, static_cast<unsigned>(after.recording.cpuMode));
    CHECK_EQ(1u, static_cast<unsigned>(after.recording.cpuSlot));
    CHECK_EQ(1u, static_cast<unsigned>(after.recording.autoRestore));
    CHECK_EQ(static_cast<u32>(cpu::kControlLab), static_cast<u32>(after.cpu.options.control));
    storage::detach();
    record::storageFree();
}

// Loading an exact v1.0.1-pre3 (layout 1, 16-area) SD file cleanly migrates/defaults
// without corrupting P1 Infinite Shield, DI Display, Input Timing Bar, Movement FX,
// Off/Frame Adv/Always study prefs, or Individual OSDs across all 3 upgrade choices.
TEST(settings_file, pre3_layout1_upgrade_contract_all_three_choices)
{
    u8 raw[storage::kSettingsFileCap];
    memset(raw, 0, sizeof(raw));

    // Exact v1.0.1-pre3 (628d3e9) area payloads: 16 areas, layout = 1.
    main::Settings src;
    memset(&src, 0, sizeof(src));
    src.general.diDisplay = 1;
    src.general.playerInfiniteShields = 2; // On
    src.controls.advanceDelay = 12;
    src.controls.startOpensMenu = 0;       // legacy Z-in-pause value (must sanitize to 1)
    src.display.hitboxes = 1; // P1
    src.osd.position = 2;                  // Top Left
    src.osd.wavedash = 1;
    src.osd.lCancel = 1;
    src.osd.maxMessages = 5;

    struct Pre3Area {
        u8 id;
        u8 gen;
        u16 off;
        u8 used;
    };
    const Pre3Area kPre3[16] = {
        {storage::kAreaGeneral, 1, offsetof(main::Settings, general), 13},
        {storage::kAreaControls, 1, offsetof(main::Settings, controls), 9},
        {storage::kAreaDisplay, 1, offsetof(main::Settings, display), 12},
        {storage::kAreaInfoHmn, 1, offsetof(main::Settings, info[0]), 10},
        {storage::kAreaInfoCpu, 1, offsetof(main::Settings, info[1]), 10},
        {storage::kAreaOsd, 1, offsetof(main::Settings, osd), 22},
        {storage::kAreaCpu, 1, offsetof(main::Settings, cpu), 64},
        {storage::kAreaRecording, 1, offsetof(main::Settings, recording), 28},
        {storage::kAreaOverlayHmn, 1, offsetof(main::Settings, overlay[0]), 18},
        {storage::kAreaOverlayCpu, 1, offsetof(main::Settings, overlay[1]), 18},
        {storage::kAreaTechInvis, 1, offsetof(main::Settings, techInvis), 2},
        {storage::kAreaCpuTables, 1, offsetof(main::Settings, cpuTables), 100},
        {storage::kAreaCharacterRng, 1, offsetof(main::Settings, characterRng), 4},
        {storage::kAreaStageOptions, 1, offsetof(main::Settings, stageOptions), 4},
        {storage::kAreaComboTrainer, 1, offsetof(main::Settings, comboTrainer), 12},
        {storage::kAreaFighterMechanics, 1, offsetof(main::Settings, fighterMechanics), 24},
    };
    u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
    storage::AreaEntry* ent = reinterpret_cast<storage::AreaEntry*>(raw + tableOff);
    u32 at = tableOff + 16u * sizeof(storage::AreaEntry);
    for (int i = 0; i < 16; i++)
    {
        u32 room = (kPre3[i].used + 3u) & ~3u;
        ent[i].id = kPre3[i].id;
        ent[i].generation = kPre3[i].gen;
        ent[i].used = kPre3[i].used;
        ent[i].offset = at;
        memcpy(raw + at, reinterpret_cast<const u8*>(&src) + kPre3[i].off, kPre3[i].used);
        at += room;
    }
    storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
    storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
    sh->areaCount = 16;
    sh->layout = 1; // pre3 v1 layout
    fh->magic = storage::kSettingsMagic;
    fh->format = storage::kSettingsFormat;
    fh->headerSize = sizeof(storage::FileHeader);
    fh->size = at;
    fh->sequence = 7;
    fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

    // Choice 1: Reset All -> all pre4 defaults (P1 Infinite Shield = Until Hit, study prefs = Off, timing/FX = Off).
    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    boot();
    REQUIRE(storage::settingsUpgradePending());
    storage::settingsUpgradeApply(storage::kUpgradeResetAll);
    frames();
    CHECK_EQ(static_cast<int>(cpu::kShieldsUntilHit), static_cast<int>(main::settings().general.playerInfiniteShields));
    CHECK_EQ(0, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(static_cast<int>(main::kDiGuideOff), static_cast<int>(main::settings().display.diVectorMode));
    CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(main::settings().osd.timingBar));
    CHECK_EQ(static_cast<int>(main::kMovementFxOff), static_cast<int>(main::settings().osd.movementFx));
    CHECK_EQ(static_cast<int>(main::kStudyOff), static_cast<int>(main::settings().inputViewerOpts.moveFrameData));
    CHECK_EQ(static_cast<int>(main::kStudyOff), static_cast<int>(main::settings().comboTrainer.meterNumbers));
    CHECK_EQ(static_cast<int>(main::kStudyOff), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));
    CHECK_EQ(1, static_cast<int>(main::settings().controls.startOpensMenu));
    storage::detach();

    // Choice 2: Reset Affected -> grown/bumped areas (General, Display, OSD, Controls) reset to pre4 defaults cleanly.
    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    boot();
    REQUIRE(storage::settingsUpgradePending());
    storage::settingsUpgradeApply(storage::kUpgradeResetAffected);
    frames();
    CHECK_EQ(static_cast<int>(cpu::kShieldsUntilHit), static_cast<int>(main::settings().general.playerInfiniteShields));
    CHECK_EQ(0, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(static_cast<int>(main::kStudyOff), static_cast<int>(main::settings().inputViewerOpts.moveFrameData));
    storage::detach();

    // Choice 3: Keep My Settings -> compatible pre3 fields kept, new pre4 fields default cleanly, no corruption.
    host::card::reset();
    host::card::put(kFileA, raw, fh->size);
    boot();
    REQUIRE(storage::settingsUpgradePending());
    storage::settingsUpgradeApply(storage::kUpgradeKeepMine);
    frames();
    CHECK_EQ(1, static_cast<int>(main::settings().general.diDisplay));
    CHECK_EQ(static_cast<int>(cpu::kShieldsUntilHit), static_cast<int>(main::settings().general.playerInfiniteShields));
    CHECK_EQ(0, static_cast<int>(main::settings().display.hitboxes));
    CHECK_EQ(static_cast<int>(main::kDiGuideOff), static_cast<int>(main::settings().display.diVectorMode));
    CHECK_EQ(2, static_cast<int>(main::settings().osd.position));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.wavedash));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.lCancel));
    CHECK_EQ(5, static_cast<int>(main::settings().osd.maxMessages));
    CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(main::settings().osd.timingBar));
    CHECK_EQ(static_cast<int>(main::kMovementFxOff), static_cast<int>(main::settings().osd.movementFx));
    CHECK_EQ(1, static_cast<int>(main::settings().osd.suggestedOsds));
    CHECK_EQ(static_cast<int>(main::kStudyOff), static_cast<int>(main::settings().inputViewerOpts.moveFrameData));
    CHECK_EQ(static_cast<int>(main::kStudyOff), static_cast<int>(main::settings().comboTrainer.meterNumbers));
    CHECK_EQ(static_cast<int>(main::kStudyOff), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));
    CHECK_EQ(1, static_cast<int>(main::settings().controls.startOpensMenu));
    storage::detach();
}

// Legacy pre-pre4 v2 SD saves (ComboTrainer used=15, InputViewer used=2) silently remap
// reordered TimingBarMode, HitboxColorMode + Launch Arrows, DiGuideMode, and kMeterNumbers bit 7
// without spamming an older-version warning banner, and rewrite cleanly on save.
TEST(settings_file, legacy_v2_silent_enum_migration)
{
    struct Case {
        u8 oldTiming;
        u8 newTiming;
        u8 oldHbColor;
        u8 newHbColor;
        u8 newArrows;
        u8 oldDi;
        u8 newDi;
        u8 oldMeters;
        u8 newMeterNums;
    };
    const Case kCases[] = {
        {1, main::kTimingBarOff,      3, main::kHitboxColorProperty, main::kStudyAlways, 8, main::kDiGuideSurvival, 0x83, main::kStudyAlways},
        {2, main::kTimingBarLCancel,  4, main::kHitboxColorPriority, main::kStudyAlways, 9, main::kDiGuideAll,      0x03, main::kStudyOff},
        {3, main::kTimingBarWavedash, 1, main::kHitboxColorProperty, main::kStudyOff,    3, main::kDiGuideOff,      0x01, main::kStudyOff},
        {4, main::kTimingBarOff,      2, main::kHitboxColorPriority, main::kStudyOff,    0, main::kDiGuideOff,      0x80, main::kStudyAlways},
    };
    for (u32 ci = 0; ci < sizeof(kCases) / sizeof(kCases[0]); ci++)
    {
        const Case& tc = kCases[ci];
        Settings defaults, chosen;
        saveChosen(defaults, chosen);
        storage::detach();

        chosen.osd.timingBar = tc.oldTiming;
        chosen.display.hitboxColorMode = tc.oldHbColor;
        chosen.display.diVectorMode = tc.oldDi;
        chosen.comboTrainer.enabledMeters = tc.oldMeters;
        chosen.comboTrainer.meterNumbers = 0;
        chosen.inputViewerOpts.hitboxArrows = 0;
        chosen.inputViewerOpts.moveFrameData = 0;

        u8 raw[storage::kSettingsFileCap];
        memset(raw, 0, sizeof(raw));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 count = 0;
        u32 body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                       reinterpret_cast<const u8*>(&chosen), storage::kAllAreas, count);
        REQUIRE(body > 0 && count == 22);
        // Shrink kAreaComboTrainer (used 16 -> 15) and kAreaInputViewer (used 4 -> 2) to match legacy pre-pre4 saves.
        storage::AreaEntry* ent = reinterpret_cast<storage::AreaEntry*>(raw + tableOff);
        for (u16 i = 0; i < count; i++)
        {
            if (ent[i].id == storage::kAreaComboTrainer)
            {
                ent[i].used = offsetof(main::ComboTrainerSettings, meterNumbers);
            }
            else if (ent[i].id == storage::kAreaInputViewer)
            {
                ent[i].used = offsetof(main::InputViewerSettings, moveFrameData);
            }
        }
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
        sh->areaCount = count;
        sh->layout = main::kSettingsVersion;
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = tableOff + body;
        fh->sequence = 10;
        fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

        host::card::reset();
        host::card::put(kFileA, raw, fh->size);
        u8* blk = boot();
        CHECK(!storage::settingsUpgradePending());
        CHECK(!storage::noticeActive());
        CHECK_EQ(1, static_cast<int>(storage::blockState(blk)->force));
        CHECK_EQ(static_cast<int>(tc.newTiming), static_cast<int>(main::settings().osd.timingBar));
        CHECK_EQ(static_cast<int>(tc.newHbColor), static_cast<int>(main::settings().display.hitboxColorMode));
        CHECK_EQ(static_cast<int>(tc.newArrows), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));
        CHECK_EQ(static_cast<int>(tc.newDi), static_cast<int>(main::settings().display.diVectorMode));
        CHECK_EQ(static_cast<int>(tc.oldMeters & main::kMeterAll), static_cast<int>(main::settings().comboTrainer.enabledMeters));
        CHECK_EQ(static_cast<int>(tc.newMeterNums), static_cast<int>(main::settings().comboTrainer.meterNumbers));

        // Closing menu writes upgraded pre4 areas; reloading must NOT migrate a second time.
        closeMenu();
        REQUIRE(host::card::has(kFileB));
        storage::detach();

        u8* blk2 = boot();
        CHECK(!storage::noticeActive());
        CHECK_EQ(0, static_cast<int>(storage::blockState(blk2)->force));
        CHECK_EQ(static_cast<int>(tc.newTiming), static_cast<int>(main::settings().osd.timingBar));
        CHECK_EQ(static_cast<int>(tc.newHbColor), static_cast<int>(main::settings().display.hitboxColorMode));
        CHECK_EQ(static_cast<int>(tc.newArrows), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));
        CHECK_EQ(static_cast<int>(tc.newDi), static_cast<int>(main::settings().display.diVectorMode));
        CHECK_EQ(static_cast<int>(tc.newMeterNums), static_cast<int>(main::settings().comboTrainer.meterNumbers));
        storage::detach();
    }

    // Broadened legacy v2 migration detection: 3-area Quick Setup save with legacy hitboxColorMode=3 / diVectorMode=8
    // migrates cleanly and sets force=1 so match save upgrades SD atomically.
    {
        host::card::reset();
        menu::quickSetup::QuickSetupData qd;
        menu::quickSetup::defaultQuickSetupData(qd);
        qd.osd.timingBar = 1;           // old All -> new 4
        qd.display.hitboxColorMode = 3;   // old Property+Arrows -> Property + hitboxArrows=Always
        qd.display.diVectorMode = 8;      // old Survival -> kDiGuideSurvival (1)
        u8 qfile[storage::kSettingsFileCap];
        u32 qsz = 0;
        REQUIRE(menu::quickSetup::patchQuickSetupAreasInFile(NULL, 0, qd, qfile, sizeof(qfile), 12, qsz));
        host::card::put(kFileA, qfile, qsz);
        storage::noticeClear();
        u8* blkQ = boot();
        CHECK(!storage::noticeActive());
        CHECK_EQ(1, static_cast<int>(storage::blockState(blkQ)->force));
        CHECK_EQ(static_cast<int>(main::kTimingBarOff), static_cast<int>(main::settings().osd.timingBar));
        CHECK_EQ(static_cast<int>(main::kHitboxColorProperty), static_cast<int>(main::settings().display.hitboxColorMode));
        CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));
        CHECK_EQ(static_cast<int>(main::kDiGuideSurvival), static_cast<int>(main::settings().display.diVectorMode));
        storage::detach();
    }

    // Post-migration v2 save with 6-byte StageOptions (prior to labItemChoice/labItemFuse)
    // must upgrade silently without re-running legacy enum remapping on timingBar or diVectorMode.
    {
        Settings defaults, chosen;
        saveChosen(defaults, chosen);
        storage::detach();
        chosen.osd.timingBar = main::kTimingBarLCancel;
        chosen.display.diVectorMode = main::kDiGuideSurvivalCombo;
        chosen.display.hitboxColorMode = main::kHitboxColorPriority;
        chosen.inputViewerOpts.hitboxArrows = main::kStudyFrameAdv;
        u8 raw[storage::kSettingsFileCap];
        memset(raw, 0, sizeof(raw));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 count = 0;
        u32 body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                       reinterpret_cast<const u8*>(&chosen), storage::kAllAreas, count);
        REQUIRE(body > 0 && count == 22);
        storage::AreaEntry* ent = reinterpret_cast<storage::AreaEntry*>(raw + tableOff);
        for (u16 i = 0; i < count; i++)
        {
            if (ent[i].id == storage::kAreaStageOptions)
            {
                ent[i].used = offsetof(main::StageOptionsSettings, labItemChoice);
            }
        }
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
        sh->areaCount = count;
        sh->layout = main::kSettingsVersion;
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = tableOff + body;
        fh->sequence = 14;
        fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

        host::card::reset();
        host::card::put(kFileA, raw, fh->size);
        storage::noticeClear();
        u8* blk6 = boot();
        CHECK(!storage::settingsUpgradePending());
        CHECK(!storage::noticeActive());
        CHECK_EQ(1, static_cast<int>(storage::blockState(blk6)->force));
        CHECK_EQ(static_cast<int>(main::kTimingBarLCancel), static_cast<int>(main::settings().osd.timingBar));
        CHECK_EQ(static_cast<int>(main::kDiGuideSurvivalCombo), static_cast<int>(main::settings().display.diVectorMode));
        CHECK_EQ(static_cast<int>(main::kHitboxColorPriority), static_cast<int>(main::settings().display.hitboxColorMode));
        CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));
        CHECK_EQ(static_cast<int>(main::kLabItemAuto), static_cast<int>(main::settings().stageOptions.labItemChoice));
        CHECK_EQ(static_cast<int>(main::kLabItemFuseNormal), static_cast<int>(main::settings().stageOptions.labItemFuse));
        CHECK_EQ(static_cast<int>(main::kKirbyCopyDefault), static_cast<int>(main::settings().stageOptions.kirbyCopyHat));
        storage::detach();
    }

    // Post-migration v2 save with 8-byte StageOptions (prior to kirbyCopyHat) must also upgrade
    // silently and keep kirbyCopyHat session-only (boots Default 0).
    {
        Settings defaults, chosen;
        saveChosen(defaults, chosen);
        storage::detach();
        chosen.stageOptions.kirbyCopyHat = main::kKirbyCopyOpponent;
        u8 raw[storage::kSettingsFileCap];
        memset(raw, 0, sizeof(raw));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 count = 0;
        u32 body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                       reinterpret_cast<const u8*>(&chosen), storage::kAllAreas, count);
        REQUIRE(body > 0 && count == 22);
        storage::AreaEntry* ent = reinterpret_cast<storage::AreaEntry*>(raw + tableOff);
        for (u16 i = 0; i < count; i++)
        {
            if (ent[i].id == storage::kAreaStageOptions)
            {
                ent[i].used = offsetof(main::StageOptionsSettings, kirbyCopyHat);
            }
        }
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
        sh->areaCount = count;
        sh->layout = main::kSettingsVersion;
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = tableOff + body;
        fh->sequence = 15;
        fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);

        host::card::reset();
        host::card::put(kFileA, raw, fh->size);
        storage::noticeClear();
        u8* blk8 = boot();
        CHECK(!storage::settingsUpgradePending());
        CHECK(!storage::noticeActive());
        CHECK_EQ(1, static_cast<int>(storage::blockState(blk8)->force));
        CHECK_EQ(static_cast<int>(main::kKirbyCopyDefault), static_cast<int>(main::settings().stageOptions.kirbyCopyHat));
        storage::detach();
    }

    // Full legacy v2 save with a non-whitelisted grown area (older kAreaControls) still sets force=1
    // alongside the older-version warning notice so closing the menu writes the migrated save.
    {
        Settings defaults, chosen;
        saveChosen(defaults, chosen);
        storage::detach();
        chosen.osd.timingBar = 2; // old L-Cancel -> new 1
        u8 raw[storage::kSettingsFileCap];
        memset(raw, 0, sizeof(raw));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 count = 0;
        u32 body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                       reinterpret_cast<const u8*>(&chosen), storage::kAllAreas, count);
        REQUIRE(body > 0 && count == 22);
        storage::AreaEntry* ent = reinterpret_cast<storage::AreaEntry*>(raw + tableOff);
        for (u16 i = 0; i < count; i++)
        {
            if (ent[i].id == storage::kAreaComboTrainer)
            {
                ent[i].used = offsetof(main::ComboTrainerSettings, meterNumbers);
            }
            else if (ent[i].id == storage::kAreaControls)
            {
                ent[i].used = 4; // older Controls area outside silent-upgrade whitelist
            }
        }
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
        sh->areaCount = count;
        sh->layout = main::kSettingsVersion;
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = tableOff + body;
        fh->sequence = 14;
        fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);
        host::card::reset();
        host::card::put(kFileA, raw, fh->size);
        storage::noticeClear();
        u8* blkC = boot();
        CHECK(storage::noticeActive());
        CHECK_EQ(1, static_cast<int>(storage::blockState(blkC)->force));
        CHECK_EQ(static_cast<int>(main::kTimingBarLCancel), static_cast<int>(main::settings().osd.timingBar));
        storage::detach();
    }

    // Current v2 Area 19 (used == 4 -> 5 for fighterTechOverlay) upgrades silently
    // without popping an upgrade notice or re-running legacy enum migration.
    {
        Settings defaults, chosen;
        saveChosen(defaults, chosen);
        storage::detach();
        chosen.osd.timingBar = main::kTimingBarLCancel; // 1 (must NOT remap to 0!)
        chosen.inputViewerOpts.moveFrameData = main::kStudyFrameAdv;
        chosen.inputViewerOpts.hitboxArrows = main::kStudyAlways;
        chosen.inputViewerOpts.fighterTechOverlay = 1;
        chosen.stageOptions.wolfFlashGuide = main::kWolfFlashOff;
        u8 raw[storage::kSettingsFileCap];
        memset(raw, 0, sizeof(raw));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 count = 0;
        u32 body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                       reinterpret_cast<const u8*>(&chosen), storage::kAllAreas, count);
        REQUIRE(body > 0 && count == 22);
        storage::AreaEntry* ent = reinterpret_cast<storage::AreaEntry*>(raw + tableOff);
        for (u16 i = 0; i < count; i++)
        {
            if (ent[i].id == storage::kAreaInputViewer)
            {
                ent[i].used = offsetof(main::InputViewerSettings, fighterTechOverlay); // 4
            }
        }
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(raw);
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(raw + sizeof(storage::FileHeader));
        sh->areaCount = count;
        sh->layout = main::kSettingsVersion;
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = tableOff + body;
        fh->sequence = 15;
        fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);
        host::card::reset();
        host::card::put(kFileA, raw, fh->size);
        storage::noticeClear();
        u8* blkD = boot();
        CHECK(!storage::settingsUpgradePending());
        CHECK(!storage::noticeActive());
        CHECK_EQ(1, static_cast<int>(storage::blockState(blkD)->force));
        CHECK_EQ(static_cast<int>(main::kTimingBarLCancel), static_cast<int>(main::settings().osd.timingBar));
        CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(main::settings().inputViewerOpts.moveFrameData));
        CHECK_EQ(static_cast<int>(main::kStudyAlways), static_cast<int>(main::settings().inputViewerOpts.hitboxArrows));
        CHECK_EQ(0, static_cast<int>(main::settings().inputViewerOpts.fighterTechOverlay));
        storage::detach();

        // Legacy v2 SD save with wolfFlashGuide != 0 migrates cleanly into fighterTechOverlay = 1
        // and clears legacy byte 404 so menu UI, summary, and live rendering stay truthful.
        chosen.stageOptions.wolfFlashGuide = main::kWolfFlashAlways;
        memset(raw, 0, sizeof(raw));
        count = 0;
        body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                   reinterpret_cast<const u8*>(&chosen), storage::kAllAreas, count);
        REQUIRE(body > 0 && count == 22);
        for (u16 i = 0; i < count; i++)
        {
            if (ent[i].id == storage::kAreaInputViewer)
            {
                ent[i].used = offsetof(main::InputViewerSettings, fighterTechOverlay); // 4
            }
        }
        sh->areaCount = count;
        sh->layout = main::kSettingsVersion;
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = tableOff + body;
        fh->sequence = 16;
        fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);
        host::card::reset();
        host::card::put(kFileA, raw, fh->size);
        storage::noticeClear();
        boot();
        CHECK_EQ(1, static_cast<int>(main::settings().inputViewerOpts.fighterTechOverlay));
        CHECK_EQ(static_cast<int>(main::kWolfFlashOff), static_cast<int>(main::settings().stageOptions.wolfFlashGuide));
        storage::detach();

        // Prior v2 save (Controls used=14, Recording used=40, InputViewer used=5) upgrades silently.
        chosen.stageOptions.wolfFlashGuide = main::kWolfFlashOff;
        chosen.controls.hideShortReplays = 0;
        chosen.controls.snapbackFilter = 1;
        chosen.recording.respawnAutoDrop = 1;
        chosen.inputViewerOpts.threatRange = 3;
        memset(raw, 0, sizeof(raw));
        count = 0;
        body = storage::writeAreas(raw + tableOff, sizeof(raw) - tableOff, tableOff,
                                   reinterpret_cast<const u8*>(&chosen), storage::kAllAreas, count);
        REQUIRE(body > 0 && count == 22);
        for (u16 i = 0; i < count; i++)
        {
            if (ent[i].id == storage::kAreaControls)
            {
                ent[i].used = offsetof(main::ControlSettings, hideShortReplays); // 14
            }
            else if (ent[i].id == storage::kAreaRecording)
            {
                ent[i].used = offsetof(main::RecordingSettings, respawnAutoDrop); // 40
            }
            else if (ent[i].id == storage::kAreaInputViewer)
            {
                ent[i].used = offsetof(main::InputViewerSettings, threatRange); // 5
            }
        }
        sh->areaCount = count;
        sh->layout = main::kSettingsVersion;
        fh->magic = storage::kSettingsMagic;
        fh->format = storage::kSettingsFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = tableOff + body;
        fh->sequence = 17;
        fh->checksum = storage::checksum(raw + storage::kChecksumFrom, fh->size - storage::kChecksumFrom);
        host::card::reset();
        host::card::put(kFileA, raw, fh->size);
        storage::noticeClear();
        u8* blkE = boot();
        CHECK(!storage::settingsUpgradePending());
        CHECK(!storage::noticeActive());
        CHECK_EQ(1, static_cast<int>(storage::blockState(blkE)->force));
        CHECK_EQ(1, static_cast<int>(main::settings().controls.hideShortReplays));
        CHECK_EQ(0, static_cast<int>(main::settings().controls.snapbackFilter));
        CHECK_EQ(0, static_cast<int>(main::settings().recording.respawnAutoDrop));
        CHECK_EQ(0, static_cast<int>(main::settings().inputViewerOpts.threatRange));
        storage::detach();
    }
}

// Session-only vs persistent SD settings split (zero SD format bump): session-only debug,
// stage/rule overrides, hitboxes, threat range, tech invis, and recording
// random percent never trigger writes on their own and always boot to vanilla
// defaults, while personal-rig preferences round-trip cleanly.
TEST(settings_file, session_only_split_preserves_rig_and_resets_session)
{
    host::card::reset();
    boot();
    Settings defaults = main::settings();

    // Mutating ONLY session-only fields must write nothing on menu close.
    Settings& s = main::settings();
    s.general.ledgeHud = 1;
    s.general.moveStaling = 0;
    s.general.playerInfiniteShields = cpu::kShieldsOn;
    s.display.hitboxes = 3;
    s.display.envCollision = 1;
    s.display.heatmap = 3;
    s.display.heatmapBounds = 1;
    s.display.heatmapOpacity = 80;
    s.display.heatmapColorFrames = 12;
    s.display.grabVisualizer = 3;
    s.display.psaInspector = main::kPsaP1;
    s.info[0].preset = 1;
    s.info[1].size = main::kInfoLarge;
    s.recording.randomPercent[0] = 35;
    s.recording.randomPercent[1] = 50;
    s.techInvis.mode = main::kTechInvisAll;
    s.techInvis.delay = 6;
    s.stageOptions.hazards = main::kStageHazardOff;
    s.stageOptions.platformMode = 1;
    s.stageOptions.ledgeGrabBox = 3;
    s.inputViewerOpts.threatRange = 3;
    s.inputViewerOpts.threatTrigger = main::kThreatTrigLedgeTrap;
    s.cpu.options.controlledBy = 2;
    s.comboTrainer.recoveryTrainer = 1;
    closeMenu();
    CHECK_EQ(0, host::card::writes());

    // Now also flip personal-rig fields so the save flushes cleanly.
    s.general.diDisplay = 1;
    s.general.frameMeter = main::kFrameMeterOn;
    s.general.comboCounter = main::kComboCounterString;
    s.controls.snapbackFilter = 1;
    s.display.inputViewer = 1;
    s.osd.timingBar = main::kTimingBarLCancel;
    s.osd.movementFx = main::kMovementFxWavedash;
    s.osd.colorblindMode = main::kColorblindDeuteran;
    s.recording.respawnAutoDrop = 1;
    s.recording.savestateRng = main::kSavestateRngFresh;
    s.inputViewerOpts.moveFrameData = main::kStudyFrameAdv;
    s.inputViewerOpts.hitboxArrows = main::kStudyFrameAdv;
    s.inputViewerOpts.fighterTechOverlay = 1;
    closeMenu();
    CHECK_EQ(1, host::card::writes());
    storage::detach();

    // Reboot: personal rig persists, every session-only field boots vanilla!
    boot();
    const Settings& after = main::settings();
    CHECK_EQ(1, static_cast<int>(after.general.diDisplay));
    CHECK_EQ(static_cast<int>(main::kFrameMeterOn), static_cast<int>(after.general.frameMeter));
    CHECK_EQ(static_cast<int>(main::kComboCounterString), static_cast<int>(after.general.comboCounter));
    CHECK_EQ(1, static_cast<int>(after.controls.snapbackFilter));
    CHECK_EQ(1, static_cast<int>(after.display.inputViewer));
    CHECK_EQ(static_cast<int>(main::kTimingBarLCancel), static_cast<int>(after.osd.timingBar));
    CHECK_EQ(static_cast<int>(main::kMovementFxWavedash), static_cast<int>(after.osd.movementFx));
    CHECK_EQ(static_cast<int>(main::kColorblindDeuteran), static_cast<int>(after.osd.colorblindMode));
    CHECK_EQ(1, static_cast<int>(after.recording.respawnAutoDrop));
    CHECK_EQ(static_cast<int>(main::kSavestateRngFresh), static_cast<int>(after.recording.savestateRng));
    CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(after.inputViewerOpts.moveFrameData));
    CHECK_EQ(static_cast<int>(main::kStudyFrameAdv), static_cast<int>(after.inputViewerOpts.hitboxArrows));
    CHECK_EQ(1, static_cast<int>(after.inputViewerOpts.fighterTechOverlay));

    CHECK_EQ(static_cast<int>(defaults.general.ledgeHud), static_cast<int>(after.general.ledgeHud));
    CHECK_EQ(static_cast<int>(defaults.general.moveStaling), static_cast<int>(after.general.moveStaling));
    CHECK_EQ(static_cast<int>(defaults.general.playerInfiniteShields),
             static_cast<int>(after.general.playerInfiniteShields));
    CHECK_EQ(0, static_cast<int>(after.display.hitboxes));
    CHECK_EQ(0, static_cast<int>(after.display.envCollision));
    CHECK_EQ(0, static_cast<int>(after.display.heatmap));
    CHECK_EQ(0, static_cast<int>(after.display.grabVisualizer));
    CHECK_EQ(0, static_cast<int>(after.display.psaInspector));
    CHECK(memcmp(defaults.info, after.info, sizeof(after.info)) == 0);
    CHECK_EQ(0, static_cast<int>(after.recording.randomPercent[0]));
    CHECK_EQ(0, static_cast<int>(after.recording.randomPercent[1]));
    CHECK(memcmp(&defaults.techInvis, &after.techInvis, sizeof(after.techInvis)) == 0);
    CHECK(memcmp(&defaults.stageOptions, &after.stageOptions, sizeof(after.stageOptions)) == 0);
    CHECK_EQ(0, static_cast<int>(after.inputViewerOpts.threatRange));
    CHECK_EQ(0, static_cast<int>(after.inputViewerOpts.threatTrigger));
    CHECK_EQ(0, static_cast<int>(after.cpu.options.controlledBy));
    CHECK_EQ(0, static_cast<int>(after.comboTrainer.recoveryTrainer));
    storage::detach();
}

TEST(recording_file, tmr_match_setup_validation_and_airborne_placement_layout)
{
    CHECK_EQ(32u, static_cast<unsigned>(sizeof(storage::Placement)));
    // Valid P+ 3.2.1b fighters (incl. Roy 0x32, Mewtwo 0x33, Knuckles 0x35), stages, and costumes.
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x35u, 0x30u, 0x02u, true, 0u, 0u, 49u, 61u) == NULL);
    CHECK(menu::training::validateMatchSetup(0x32u, 0x2Du, 0x33u, 0x2Eu, 0x2Eu, true, 62u, 1u, 10u, 10u) == NULL);
    // Reject invalid fighter (solo Nana 0x12, Alloys 0x2E..0x31, unused 0x34, out of range 0x99).
    CHECK(menu::training::validateMatchSetup(0x12u, 0x10u, 0x07u, 0x07u, 0x02u, false, 0, 0, 0, 0) != NULL);
    CHECK(menu::training::validateMatchSetup(0x2Eu, 0x07u, 0x07u, 0x07u, 0x02u, false, 0, 0, 0, 0) != NULL);
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x34u, 0x07u, 0x02u, false, 0, 0, 0, 0) != NULL);
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x99u, 0x07u, 0x02u, false, 0, 0, 0, 0) != NULL);
    // Reject invalid CSS icon (> 0x35).
    CHECK(menu::training::validateMatchSetup(0x07u, 0x40u, 0x07u, 0x07u, 0x02u, false, 0, 0, 0, 0) != NULL);
    // Reject invalid stage (0x00, 0x0A, 0x99, 0x102).
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x07u, 0x07u, 0x00u, false, 0, 0, 0, 0) != NULL);
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x07u, 0x07u, 0x0Au, false, 0, 0, 0, 0) != NULL);
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x07u, 0x07u, 0x102u, false, 0, 0, 0, 0) != NULL);
    // Reject invalid costume byte (50..60 or >= 63).
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x07u, 0x07u, 0x02u, true, 55u, 0u, 0u, 0u) != NULL);
    CHECK(menu::training::validateMatchSetup(0x07u, 0x07u, 0x07u, 0x07u, 0x02u, true, 0u, 0u, 0u, 80u) != NULL);
}
