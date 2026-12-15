// Bests file and per-character personal bests tests.
#include "extra/scenario_presets_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/test.h"
#include "main/settings.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/settings_file.h"
#include "menu/bests_file.h"
#include "menu/session.h"
#include "shared/drill_session.h"
#include "shared/per_char_bests.h"
#include <sr/sr_common.h>
#include <string.h>

// ---- test_bests.cpp ----
namespace bests_base_unit {
using namespace tm;
using drills::Session;

namespace {
    const char kFileA[] = "bests-a.bin";
    const char kFileB[] = "bests-b.bin";
    const u32 kBestsMagic = 0x544D4246; // "TMBF"
    const u32 kHeadV1 = sizeof(storage::FileHeader) + 4;
    const u32 kHead = sizeof(storage::FileHeader) + 8;
    const u32 kBestsBufCap = 4096;

    // A boot: the stub's block is all zero; the drill list's first load
    // makes the session (and reads the card).
    Session& boot()
    {
        menu::bests::detach();
        host::log::clear();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        return *menu::attachSession(block);
    }

    // The list loaded again after a match, then a few rendered frames.
    Session& backFromMatch()
    {
        Session& s = *menu::attachSession(host::fakes::block());
        for (int i = 0; i < 4; i++)
        {
            menu::bests::update();
        }
        return s;
    }

    storage::FileHeader* header(const char* name)
    {
        return reinterpret_cast<storage::FileHeader*>(host::card::data(name));
    }

    u16* fileBests(const char* name)
    {
        return reinterpret_cast<u16*>(host::card::data(name) + kHead);
    }

    void reseal(const char* name)
    {
        storage::FileHeader* h = header(name);
        h->checksum = storage::checksum(host::card::data(name) + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
    }
    enum {
        kSlotA = 7,
        kSlotB = 9,
        kSlotC = 16,
        kSlotD = 6,
        kSlotE = 3
    };
}

TEST(bests_file, the_better_of_two_bests)
{
    CHECK_EQ(7, drills::betterBest(kSlotA, 7, 3));
    CHECK_EQ(7, drills::betterBest(kSlotA, 0, 7));
    CHECK_EQ(25, drills::betterBest(kSlotB, 25, 0));
}

TEST(bests_file, an_empty_card_and_no_best_writes_nothing)
{
    Session& s = boot();
    CHECK_LOG("bests: files: a file not found (0), b file not found (0)");
    CHECK_EQ(0, s.best[kSlotA]);
    backFromMatch();
    CHECK_EQ(0, host::card::fileCount());
    CHECK_EQ(0, host::card::writes());
}

TEST(bests_file, saved_after_a_match_and_back_after_a_restart)
{
    Session& s = boot();
    s.best[kSlotA] = 6;
    s.best[kSlotB] = 21;
    backFromMatch();
    REQUIRE(host::card::has(kFileA));
    CHECK_EQ(1, header(kFileA)->sequence);
    CHECK_EQ(storage::kOk, storage::checkHeader(host::card::data(kFileA), header(kFileA)->size, kBestsMagic, 2, true));
    CHECK_EQ(6, fileBests(kFileA)[kSlotA]);
    CHECK_LOG("bests: saved to bests-a.bin (save 1, 3688 bytes)");

    // Back again with nothing new: no write.
    int writes = host::card::writes();
    backFromMatch();
    CHECK_EQ(writes, host::card::writes());

    Session& t = boot();
    CHECK_LOG("bests: loaded from bests-a.bin (save 1): 2 drills with a best");
    CHECK_EQ(6, t.best[kSlotA]);
    CHECK_EQ(21, t.best[kSlotB]);

    // A better one goes to the other file; the next boot takes the newest.
    t.best[kSlotA] = 9;
    backFromMatch();
    REQUIRE(host::card::has(kFileB));
    CHECK_EQ(2, header(kFileB)->sequence);
    Session& u = boot();
    CHECK_LOG("bests: loaded from bests-b.bin (save 2)");
    CHECK_EQ(9, u.best[kSlotA]);
    menu::bests::detach();
}

// Reset All Settings is the lab's (main::resetSettings, the block's first
// 576 bytes, and the settings file): the session and these files are not
// part of it.
TEST(bests_file, reset_all_settings_leaves_the_bests)
{
    Session& s = boot();
    s.best[kSlotA] = 4;
    backFromMatch();
    REQUIRE(host::card::has(kFileA));
    int writes = host::card::writes();
    main::loadSettings(host::fakes::block());
    main::resetSettings();
    storage::settingsReset();
    CHECK_EQ(4, s.best[kSlotA]);
    backFromMatch();
    CHECK_EQ(writes, host::card::writes());
    CHECK_EQ(4, fileBests(kFileA)[kSlotA]);
    menu::bests::detach();
}

TEST(bests_file, a_locked_card_keeps_the_bests_for_the_session_only)
{
    Session& s = boot();
    s.best[kSlotC] = 3;
    backFromMatch();
    REQUIRE(host::card::has(kFileA));
    u8 before[kBestsBufCap];
    REQUIRE(host::card::size(kFileA) <= sizeof(before));
    memcpy(before, host::card::data(kFileA), host::card::size(kFileA));

    s.best[kSlotC] = 5;
    host::card::setLocked(true);
    host::log::clear();
    backFromMatch();
    CHECK(!host::card::has(kFileB));
    CHECK(memcmp(before, host::card::data(kFileA), host::card::size(kFileA)) == 0);
    CHECK_EQ(5, s.best[kSlotC]);
    CHECK(!host::log::contains("bests: saved"));
    CHECK_LOG("bests: save to bests-b.bin failed");

    // Unlocked: still to be saved.
    host::card::setLocked(false);
    backFromMatch();
    REQUIRE(host::card::has(kFileB));
    CHECK_EQ(5, fileBests(kFileB)[kSlotC]);
    menu::bests::detach();
}

TEST(bests_file, a_damaged_or_newer_file_is_not_used)
{
    Session& s = boot();
    s.best[kSlotD] = 4;
    backFromMatch();
    menu::bests::detach();

    fileBests(kFileA)[kSlotD] = 40; // not resealed
    Session& t = boot();
    CHECK_LOG("bests: files: a the file is damaged (0), b file not found (0)");
    CHECK_EQ(0, t.best[kSlotD]);

    // A newer format: not used, and nothing is written for the session.
    fileBests(kFileA)[kSlotD] = 4;
    header(kFileA)->format = 3;
    header(kFileA)->sequence = 9;
    reseal(kFileA);
    u8 newerA[kBestsBufCap];
    u32 sizeA = host::card::size(kFileA);
    REQUIRE(sizeA <= sizeof(newerA));
    memcpy(newerA, host::card::data(kFileA), sizeA);
    Session& u = boot();
    CHECK_LOG("bests: files: a made by a newer version (9)");
    CHECK_EQ(0, u.best[kSlotD]);
    int writes = host::card::writes();
    u.best[kSlotD] = 2;
    backFromMatch();
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kFileB));
    CHECK(memcmp(newerA, host::card::data(kFileA), sizeA) == 0);
    CHECK_EQ(2, u.best[kSlotD]);
    menu::bests::detach();

    // Dual-slot downgrade: valid format-2 slot A (seq 10) + valid newer-format slot B (seq 11).
    header(kFileA)->format = 2;
    header(kFileA)->sequence = 10;
    reseal(kFileA);
    u8 olderA[kBestsBufCap];
    memcpy(olderA, host::card::data(kFileA), sizeA);
    u8 newerB[kBestsBufCap];
    memcpy(newerB, olderA, sizeA);
    reinterpret_cast<storage::FileHeader*>(newerB)->format = 3;
    reinterpret_cast<storage::FileHeader*>(newerB)->sequence = 11;
    host::card::put(kFileB, newerB, sizeA);
    reseal(kFileB);
    memcpy(newerB, host::card::data(kFileB), sizeA);

    Session& v = boot();
    CHECK_EQ(0, v.best[kSlotD]);
    writes = host::card::writes();
    v.best[kSlotD] = 7;
    backFromMatch();
    CHECK_EQ(writes, host::card::writes());
    CHECK(memcmp(olderA, host::card::data(kFileA), sizeA) == 0);
    CHECK(memcmp(newerB, host::card::data(kFileB), sizeA) == 0);
    CHECK_EQ(7, v.best[kSlotD]);
    menu::bests::detach();

    // Corrupt newer-format slot B (bad checksum): ignored as kCorrupt, slot A loads, saving stays on.
    header(kFileB)->sequence = 99; // invalidates checksum
    Session& w = boot();
    CHECK_LOG("bests: files: a done (10), b the file is damaged (0)");
    CHECK_EQ(4, w.best[kSlotD]);
    CHECK_EQ(0, w.cardNewer);
    writes = host::card::writes();
    w.best[kSlotD] = 8;
    backFromMatch();
    CHECK_EQ(writes + 1, host::card::writes());
    CHECK_EQ(11u, header(kFileB)->sequence);
    CHECK_EQ(8, fileBests(kFileB)[kSlotD]);
    menu::bests::detach();
}

// A file with more slots than this version knows (a later one) gives the
// ones it knows; one with fewer (an earlier one) leaves the rest at none.
TEST(bests_file, files_with_more_or_fewer_slots)
{
    u8 file[320];
    memset(file, 0, sizeof(file));
    storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(file);
    u16* count = reinterpret_cast<u16*>(file + sizeof(storage::FileHeader));
    u16* best = reinterpret_cast<u16*>(file + kHeadV1);
    h->magic = kBestsMagic;
    h->format = 1;
    h->headerSize = sizeof(storage::FileHeader);
    h->sequence = 1;
    best[kSlotA] = 8;
    best[40] = 99;
    *count = 48;
    h->size = kHeadV1 + 48 * 2;
    h->checksum = storage::checksum(file + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
    host::card::put(kFileA, file, h->size);
    Session& s = boot();
    CHECK_EQ(8, s.best[kSlotA]);

    *count = 4; // ids 0-3: slot 7 is past them
    best[kSlotE] = 2;
    h->size = kHeadV1 + 4 * 2;
    h->checksum = storage::checksum(file + storage::kChecksumFrom, h->size - storage::kChecksumFrom);
    host::card::put(kFileA, file, h->size);
    Session& t = boot();
    CHECK_EQ(2, t.best[kSlotE]);
    CHECK_EQ(0, t.best[kSlotA]);
    menu::bests::detach();
}

TEST(bests_file, detach_finishes_a_save)
{
    Session& s = boot();
    host::card::setDelay(5);
    s.best[kSlotA] = 3;
    menu::attachSession(host::fakes::block());
    menu::bests::update();
    menu::bests::detach();
    REQUIRE(host::card::has(kFileA));
    CHECK_EQ(3, fileBests(kFileA)[kSlotA]);
    CHECK_EQ(1, s.cardSequence);
}

TEST(bests_file, a_short_read_uses_heap_and_does_not_double_free)
{
    Session& s = boot();
    s.best[kSlotA] = 5;
    backFromMatch(); // save 1 to a
    s.best[kSlotA] = 9;
    backFromMatch(); // save 2 to b
    menu::bests::detach();

    // Short read on slot 0's header read: slot 1 still loads, no non-heap free.
    host::card::setShortRead(1);
    Session& t = boot();
    CHECK_EQ(9, t.best[kSlotA]);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    menu::bests::detach();

    // Short read on slot 0's body read: slot 1 still loads, no double-free.
    host::card::setShortRead(2);
    Session& u = boot();
    CHECK_EQ(9, u.best[kSlotA]);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    menu::bests::detach();

    // Errored read returning status == 1 after readSDFile freed `buf`: no double-free.
    host::card::setReadStatus(1, 1, true);
    Session& v = boot();
    CHECK_EQ(9, v.best[kSlotA]);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    menu::bests::detach();

    // Write uses Heaps::Network buffer and frees it cleanly once complete; on kBusy
    // timeout at detach, leaves the heap block allocated so async DMA stays safe.
    v.best[kSlotA] = 12;
    host::card::setDelay(10);
    menu::attachSession(host::fakes::block());
    CHECK_EQ(1, host::fakes::heapBlocks(Heaps::Network));
    menu::bests::detach();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
}

TEST(bests_file, corrupt_sequence_is_ignored_and_wrap_around_is_harmless)
{
    Session& s = boot();
    s.best[kSlotA] = 4;
    backFromMatch();
    REQUIRE(host::card::has(kFileA));
    menu::bests::detach();
    u32 size = host::card::size(kFileA);
    u8 good[kBestsBufCap];
    REQUIRE(size <= sizeof(good));
    memcpy(good, host::card::data(kFileA), size);

    // Corrupt file with sequence 0xFFFFFFFF must not seed cardSequence.
    header(kFileA)->sequence = 0xFFFFFFFFu;
    fileBests(kFileA)[kSlotA] = 99; // bad checksum
    Session& t = boot();
    CHECK_EQ(0u, t.cardSequence);
    t.best[kSlotA] = 5;
    backFromMatch();
    CHECK_EQ(1u, header(kFileA)->sequence);
    menu::bests::detach();

    // Wrap-around at 0xFFFFFFFF: next save wraps to 1, and 1 beats 0xFFFFFFFF.
    host::card::remove(kFileB);
    host::card::put(kFileA, good, size);
    header(kFileA)->sequence = 0xFFFFFFFFu;
    reseal(kFileA);
    Session& u = boot();
    CHECK_EQ(0xFFFFFFFFu, u.cardSequence);
    CHECK_EQ(4, u.best[kSlotA]);
    u.best[kSlotA] = 8;
    backFromMatch();
    REQUIRE(host::card::has(kFileB));
    CHECK_EQ(1u, header(kFileB)->sequence);
    menu::bests::detach();

    Session& v = boot();
    CHECK_EQ(1u, v.cardSequence);
    CHECK_EQ(8, v.best[kSlotA]);
    v.best[kSlotA] = 12;
    backFromMatch();
    CHECK_EQ(2u, header(kFileA)->sequence);
    menu::bests::detach();

    Session& w = boot();
    CHECK_EQ(2u, w.cardSequence);
    CHECK_EQ(12, w.best[kSlotA]);
    menu::bests::detach();
}
} // namespace bests_base_unit

// ---- test_per_char_bests.cpp ----
namespace bests_char_unit {
using namespace tm;

namespace {
    const char kFileA[] = "bests-a.bin";
    const char kFileB[] = "bests-b.bin";
    const u32 kBestsMagic = 0x544D4246u; // "TMBF"
    const u32 kHeadV1 = sizeof(storage::FileHeader) + 4u;
    const u32 kHeadV2 = sizeof(storage::FileHeader) + 8u;

    enum {
        kGmMario = 0x00,
        kGmFox = 0x07,
        kGmIceClimbers = 0x10,
        kGmNana = 0x12,
        kGmGanondorf = 0x16,
        kGmKnuckles = 0x35
    };

    drills::Session& bootMenu()
    {
        menu::bests::detach();
        host::log::clear();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        return *menu::attachSession(block);
    }

    drills::Session& returnFromMatch()
    {
        drills::Session& s = *menu::attachSession(host::fakes::block());
        for (int i = 0; i < 4; i++)
        {
            menu::bests::update();
        }
        return s;
    }

    extra::StageGeometry makeBattlefieldGeom()
    {
        extra::StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.floor.valid = true;
        g.floor.leftX = -68.4f;
        g.floor.rightX = 68.4f;
        g.floor.centerY = 0.0f;
        g.hasLedges = true;
        g.leftLedge.x = -68.4f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 68.4f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.blast.valid = true;
        g.blast.left = -224.0f;
        g.blast.right = 224.0f;
        g.blast.top = 200.0f;
        g.blast.bottom = -108.0f;
        g.platformCount = 3;
        g.platforms[0].valid = true;
        g.platforms[0].leftX = -57.6f;
        g.platforms[0].rightX = -20.0f;
        g.platforms[0].y = 27.2f;
        g.platforms[1].valid = true;
        g.platforms[1].leftX = 20.0f;
        g.platforms[1].rightX = 57.6f;
        g.platforms[1].y = 27.2f;
        g.platforms[2].valid = true;
        g.platforms[2].leftX = -18.8f;
        g.platforms[2].rightX = 18.8f;
        g.platforms[2].y = 54.4f;
        return g;
    }

    extra::ScenarioConfig makeScenarioCfg(u8 preset)
    {
        extra::ScenarioConfig cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.preset = preset;
        cfg.autoReset = 1;
        cfg.side = extra::kScenarioSideRight;
        return cfg;
    }

    extra::ScenarioStepInput makeNeutralInput(const extra::StageGeometry& geom)
    {
        extra::ScenarioStepInput in;
        memset(&in, 0, sizeof(in));
        in.hmnStatus = 0x00; // Wait
        in.hmnX = -10.0f;
        in.hmnY = 0.0f;
        in.hmnActionable = true;
        in.cpuStatus = 0x00;
        in.cpuX = 10.0f;
        in.cpuY = 0.0f;
        in.cpuActionable = true;
        in.cpuFtKind = 6; // Fox
        in.cpuTechDist = 6;
        in.geom = geom;
        return in;
    }

    // Steps scenario + syncs streak/PB + flushes to session on PB improvement.
    void stepAndSync(extra::ScenarioState& st, const extra::ScenarioConfig& cfg,
                     const extra::ScenarioStepInput& in, main::Settings& s,
                     drills::Session* sess, int gmKind, extra::ScenarioStepAction& act)
    {
        u8 prevPreset = st.activePreset;
        u32 prevComp = st.completionCount;
        u32 prevReset = st.resetCount;
        u16 prevTechBest = st.techBest;
        u16 prevScenBest = st.scenarioBest;
        if (cfg.preset != prevPreset)
        {
            extra::scenarioFlushPerCharBests(st, prevPreset, sess, gmKind);
        }
        extra::stepScenario(st, cfg, in, s, act);
        if (st.activePreset != prevPreset)
        {
            bool spawned = st.resetCount > prevReset;
            extra::scenarioLoadPerCharBests(st, st.activePreset, sess, gmKind);
            st.scenarioRepArmed = spawned;
        }
        else if (extra::scenarioSyncStreakAfterStep(st, prevPreset, prevComp, prevReset, prevTechBest, prevScenBest))
        {
            extra::scenarioFlushPerCharBests(st, st.activePreset, sess, gmKind);
        }
    }
}

TEST(per_char_bests, canonical_fighter_and_all_42_css_icons)
{
    // canonicalBestFighter maps valid gmKinds 0..55, collapses Nana (0x12) -> Ice Climbers (0x10).
    CHECK_EQ(kGmMario, drills::canonicalBestFighter(kGmMario));
    CHECK_EQ(kGmFox, drills::canonicalBestFighter(kGmFox));
    CHECK_EQ(kGmIceClimbers, drills::canonicalBestFighter(kGmIceClimbers));
    CHECK_EQ(kGmIceClimbers, drills::canonicalBestFighter(kGmNana));
    CHECK_EQ(kGmKnuckles, drills::canonicalBestFighter(kGmKnuckles));
    CHECK_EQ(55, drills::canonicalBestFighter(55));
    CHECK_EQ(-1, drills::canonicalBestFighter(-1));
    CHECK_EQ(-1, drills::canonicalBestFighter(56));
    CHECK_EQ(-1, drills::canonicalBestFighter(255));

    // All 42 P+ 3.2.1 CSS icon mappings (MuSelchkind -> gmCharacterKind).
    struct IconExpect {
        int icon;
        int gmKind;
    };
    static const IconExpect kAll42[42] = {
        {0x00, 0x00}, // Mario
        {0x01, 0x01}, // Donkey Kong
        {0x02, 0x02}, // Link
        {0x03, 0x03}, // Samus
        {0x04, 0x04}, // Zero Suit Samus
        {0x05, 0x05}, // Yoshi
        {0x06, 0x06}, // Kirby
        {0x07, 0x07}, // Fox
        {0x08, 0x08}, // Pikachu
        {0x09, 0x09}, // Luigi
        {0x0A, 0x0A}, // Captain Falcon
        {0x0B, 0x0B}, // Ness
        {0x0C, 0x0C}, // Bowser
        {0x0D, 0x0D}, // Peach
        {0x0E, 0x0E}, // Zelda
        {0x0F, 0x0F}, // Sheik
        {0x10, 0x10}, // Ice Climbers
        {0x11, 0x13}, // Marth
        {0x12, 0x14}, // Mr. Game & Watch
        {0x13, 0x15}, // Falco
        {0x14, 0x16}, // Ganondorf
        {0x15, 0x17}, // Wario
        {0x16, 0x18}, // Meta Knight
        {0x17, 0x19}, // Pit
        {0x18, 0x1A}, // Olimar
        {0x19, 0x1B}, // Lucas
        {0x1A, 0x1C}, // Diddy Kong
        {0x1F, 0x23}, // Dedede
        {0x20, 0x24}, // Lucario
        {0x21, 0x25}, // Ike
        {0x22, 0x26}, // R.O.B.
        {0x23, 0x27}, // Jigglypuff
        {0x24, 0x28}, // Toon Link
        {0x25, 0x29}, // Wolf
        {0x26, 0x2A}, // Snake
        {0x27, 0x2B}, // Sonic
        {0x2A, 0x1E}, // Charizard
        {0x2B, 0x20}, // Squirtle
        {0x2C, 0x22}, // Ivysaur
        {0x2D, 0x32}, // Roy
        {0x2E, 0x33}, // Mewtwo
        {0x30, 0x35}  // Knuckles
    };
    bool seenGm[drills::kPerCharBestFighters];
    memset(seenGm, 0, sizeof(seenGm));
    for (int i = 0; i < 42; i++)
    {
        int got = drills::cssIconToGmKind(kAll42[i].icon);
        CHECK_EQ(kAll42[i].gmKind, got);
        int canon = drills::canonicalBestFighter(got);
        REQUIRE(canon >= 0 && canon < drills::kPerCharBestFighters);
        CHECK(!seenGm[canon]);
        seenGm[canon] = true;
    }

    // Empty (0x28), Random (0x29), unused gaps, and out-of-range icons -> -1.
    CHECK_EQ(-1, drills::cssIconToGmKind(0x28));
    CHECK_EQ(-1, drills::cssIconToGmKind(0x29));
    CHECK_EQ(-1, drills::cssIconToGmKind(0x1B));
    CHECK_EQ(-1, drills::cssIconToGmKind(0x1C));
    CHECK_EQ(-1, drills::cssIconToGmKind(0x1D));
    CHECK_EQ(-1, drills::cssIconToGmKind(0x1E));
    CHECK_EQ(-1, drills::cssIconToGmKind(0x2F));
    CHECK_EQ(-1, drills::cssIconToGmKind(-1));
    CHECK_EQ(-1, drills::cssIconToGmKind(0x31));
    CHECK_EQ(-1, drills::cssIconToGmKind(0xFF));
}

TEST(per_char_bests, css_pill_mode_for_every_mode_and_scenario)
{
    // Training Lab (General Lab)
    drills::CssPillMode lab = drills::cssPillModeFor(drills::kDrillNone, 0);
    CHECK(lab.visible);
    CHECK(strcmp(lab.label, "Max Combos") == 0);
    CHECK_EQ(static_cast<int>(drills::kBestSlotMaxCombo), lab.slot);

    // Combo Lab scenario
    drills::CssPillMode combo = drills::cssPillModeFor(drills::kDrillNone, extra::kScenarioComboLab);
    CHECK(combo.visible);
    CHECK(strcmp(combo.label, "Max Combos") == 0);
    CHECK_EQ(static_cast<int>(drills::kBestSlotMaxCombo), combo.slot);

    // Break the Targets
    drills::CssPillMode btt = drills::cssPillModeFor(drills::kDrillBreakTargets, 0);
    CHECK(btt.visible);
    CHECK(strcmp(btt.label, "Personal Best") == 0);
    CHECK_EQ(static_cast<int>(drills::kBestSlotBreakTargets), btt.slot);

    // Shield Pressure / OoS must hide the silver pill cleanly
    drills::CssPillMode sp = drills::cssPillModeFor(drills::kDrillNone, extra::kScenarioShieldPressure);
    CHECK(!sp.visible);
    CHECK_EQ(-1, sp.slot);

    // All 15 streak drills (1..15)
    for (u8 d = drills::kDrillLedgedash; d <= drills::kDrillSnakeRecovery; d++)
    {
        drills::CssPillMode pm = drills::cssPillModeFor(d, 0);
        CHECK(pm.visible);
        CHECK(strcmp(pm.label, "Best Streak") == 0);
        CHECK_EQ(static_cast<int>(d), pm.slot);
    }

    // Techchase + Edgeguard + all 5 pass/fail scenarios
    struct ScenPill {
        u8 preset;
        int expectedSlot;
    };
    static const ScenPill kScens[7] = {
        {extra::kScenarioTechchase, drills::kBestSlotTechchase},
        {extra::kScenarioEdgeguard, drills::kBestSlotEdgeguard},
        {extra::kScenarioShieldDrop, drills::kBestSlotShieldDrop},
        {extra::kScenarioLedgetech, drills::kBestSlotLedgetech},
        {extra::kScenarioSlideOff, drills::kBestSlotSlideOff},
        {extra::kScenarioGrabDefense, drills::kBestSlotGrabDefense},
        {extra::kScenarioMultiHitSdi, drills::kBestSlotMultiHitSdi}
    };
    for (int i = 0; i < 7; i++)
    {
        drills::CssPillMode pm = drills::cssPillModeFor(drills::kDrillNone, kScens[i].preset);
        CHECK(pm.visible);
        CHECK(strcmp(pm.label, "Best Streak") == 0);
        CHECK_EQ(kScens[i].expectedSlot, pm.slot);
    }

    // Invalid scenario ID hides pill
    drills::CssPillMode inv = drills::cssPillModeFor(drills::kDrillNone, extra::kScenarioCount);
    CHECK(!inv.visible);
    CHECK_EQ(-1, inv.slot);
}

TEST(per_char_bests, fox_vs_ganondorf_isolation_overall_max_and_reset)
{
    drills::Session sess;
    memset(&sess, 0, sizeof(sess));
    sess.magic = drills::kSessionMagic;
    sess.version = drills::kSessionVersion;

    drills::PerCharBests table;
    drills::initPerCharBests(table);
    drills::setPerCharBests(sess, &table);

    // Fox records Wavedash 12; Ganondorf records 5.
    CHECK_EQ(12u, drills::recordPerCharBest(&sess, drills::kDrillWavedash, kGmFox, 12));
    CHECK_EQ(5u, drills::recordPerCharBest(&sess, drills::kDrillWavedash, kGmGanondorf, 5));
    CHECK_EQ(12u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmFox));
    CHECK_EQ(5u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmGanondorf));
    CHECK_EQ(0u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmMario));
    CHECK_EQ(12u, sess.best[drills::kDrillWavedash]);
    CHECK_EQ(12u, drills::getOverallBest(&sess, drills::kDrillWavedash));

    // Lower attempt does not regress Fox's PB.
    CHECK_EQ(12u, drills::recordPerCharBest(&sess, drills::kDrillWavedash, kGmFox, 7));
    CHECK_EQ(12u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmFox));

    // Ganondorf surpasses Fox (18): overall max updates to 18 while Fox stays 12.
    CHECK_EQ(18u, drills::recordPerCharBest(&sess, drills::kDrillWavedash, kGmGanondorf, 18));
    CHECK_EQ(18u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmGanondorf));
    CHECK_EQ(12u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmFox));
    CHECK_EQ(18u, sess.best[drills::kDrillWavedash]);
    CHECK_EQ(18u, drills::getOverallBest(&sess, drills::kDrillWavedash));

    // Nana (0x12) folds cleanly into Ice Climbers (0x10).
    CHECK_EQ(9u, drills::recordPerCharBest(&sess, drills::kBestSlotMaxCombo, kGmNana, 9));
    CHECK_EQ(9u, drills::getPerCharBest(&sess, drills::kBestSlotMaxCombo, kGmIceClimbers));
    CHECK_EQ(9u, drills::getPerCharBest(&sess, drills::kBestSlotMaxCombo, kGmNana));

    // Reset clears both global and per-character tables and flags resetBestsPending.
    drills::resetAllBests(&sess);
    CHECK_EQ(1u, sess.resetBestsPending);
    CHECK_EQ(0u, sess.best[drills::kDrillWavedash]);
    CHECK_EQ(0u, sess.best[drills::kBestSlotMaxCombo]);
    CHECK_EQ(0u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmFox));
    CHECK_EQ(0u, drills::getPerCharBest(&sess, drills::kDrillWavedash, kGmGanondorf));
    CHECK_EQ(0u, drills::getPerCharBest(&sess, drills::kBestSlotMaxCombo, kGmIceClimbers));
    CHECK_EQ(drills::perCharChecksum(NULL), drills::perCharChecksum(&table));
}

TEST(per_char_bests, v2_sd_persistence_v1_upgrade_newer_guard_and_reset_and_save)
{
    // 1. Fresh boot -> record per-character PBs -> save writes v2 (3688 B) -> reboot restores both.
    drills::Session& s = bootMenu();
    REQUIRE(drills::perCharBestsOf(&s) != NULL);
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));

    drills::recordPerCharBest(&s, drills::kDrillWavedash, kGmFox, 14);
    drills::recordPerCharBest(&s, drills::kDrillWavedash, kGmGanondorf, 6);
    drills::recordPerCharBest(&s, drills::kBestSlotMaxCombo, kGmFox, 11);
    returnFromMatch();
    REQUIRE(host::card::has(kFileA));
    const storage::FileHeader* hA = reinterpret_cast<const storage::FileHeader*>(host::card::data(kFileA));
    CHECK_EQ(2u, hA->format);
    CHECK_EQ(1u, hA->sequence);
    CHECK_EQ(static_cast<u32>(kHeadV2 + 64u + drills::kPerCharBestPayloadBytes), hA->size);
    CHECK_EQ(storage::kOk, storage::checkHeader(host::card::data(kFileA), hA->size, kBestsMagic, 2, true));

    // Unchanged return must NOT write again.
    int writes = host::card::writes();
    returnFromMatch();
    CHECK_EQ(writes, host::card::writes());

    // Reboot restores per-character and global bests accurately.
    drills::Session& s2 = bootMenu();
    CHECK_EQ(14u, drills::getPerCharBest(&s2, drills::kDrillWavedash, kGmFox));
    CHECK_EQ(6u, drills::getPerCharBest(&s2, drills::kDrillWavedash, kGmGanondorf));
    CHECK_EQ(0u, drills::getPerCharBest(&s2, drills::kDrillWavedash, kGmMario));
    CHECK_EQ(11u, drills::getPerCharBest(&s2, drills::kBestSlotMaxCombo, kGmFox));
    CHECK_EQ(14u, s2.best[drills::kDrillWavedash]);
    CHECK_EQ(11u, s2.best[drills::kBestSlotMaxCombo]);

    // 2. Per-char-only change (Mario 4 < overall 14): Session::best[] unchanged, MUST still save v2!
    drills::recordPerCharBest(&s2, drills::kDrillWavedash, kGmMario, 4);
    CHECK_EQ(14u, s2.best[drills::kDrillWavedash]);
    writes = host::card::writes();
    returnFromMatch();
    CHECK_EQ(writes + 1, host::card::writes());
    REQUIRE(host::card::has(kFileB));

    drills::Session& s3 = bootMenu();
    CHECK_EQ(4u, drills::getPerCharBest(&s3, drills::kDrillWavedash, kGmMario));
    CHECK_EQ(14u, drills::getPerCharBest(&s3, drills::kDrillWavedash, kGmFox));

    // 3. resetAndSave() on locked card keeps resetBestsPending=1 after write fails; unlocked flushes zeroed v2.
    host::card::setLocked(true);
    menu::bests::resetAndSave(s3);
    for (int i = 0; i < 4; i++)
    {
        menu::bests::update();
    }
    CHECK_EQ(1u, s3.resetBestsPending);
    CHECK_EQ(0u, s3.best[drills::kDrillWavedash]);
    CHECK_EQ(0u, drills::getPerCharBest(&s3, drills::kDrillWavedash, kGmFox));
    CHECK_LOG("bests: save to bests-a.bin failed");

    host::card::setLocked(false);
    returnFromMatch();
    CHECK_EQ(0u, s3.resetBestsPending);

    drills::Session& s4 = bootMenu();
    CHECK_EQ(0u, s4.best[drills::kDrillWavedash]);
    CHECK_EQ(0u, drills::getPerCharBest(&s4, drills::kDrillWavedash, kGmFox));
    CHECK_EQ(0u, drills::getPerCharBest(&s4, drills::kBestSlotMaxCombo, kGmFox));

    // resetAndSave() while a prior PB write is in flight queues an automatic retry
    // so update() flushes the reset write once the in-flight write finishes.
    drills::recordPerCharBest(&s4, drills::kDrillLCancel, kGmFox, 17);
    host::card::setDelay(5);
    menu::bests::save(s4);
    CHECK(menu::bests::resetAndSave(s4)); // queued behind in-flight write
    CHECK_EQ(1u, s4.resetBestsPending);
    for (int i = 0; i < 32; i++)
    {
        menu::bests::update();
    }
    host::card::setDelay(0);
    // Queued reset write automatically flushed after the first write completed!
    CHECK_EQ(0u, s4.resetBestsPending);
    drills::Session& s5 = bootMenu();
    CHECK_EQ(0u, s5.best[drills::kDrillLCancel]);
    CHECK_EQ(0u, drills::getPerCharBest(&s5, drills::kDrillLCancel, kGmFox));
    menu::bests::detach();

    // 4. Backward-compatible format v1 read + clean v2 upgrade.
    host::card::remove(kFileA);
    host::card::remove(kFileB);
    u8 v1[128];
    memset(v1, 0, sizeof(v1));
    storage::FileHeader* vh = reinterpret_cast<storage::FileHeader*>(v1);
    u16* v1Head = reinterpret_cast<u16*>(v1 + sizeof(storage::FileHeader));
    u16* v1Best = reinterpret_cast<u16*>(v1 + kHeadV1);
    vh->magic = kBestsMagic;
    vh->format = 1;
    vh->headerSize = sizeof(storage::FileHeader);
    vh->sequence = 5;
    v1Head[0] = drills::kBestSlots;
    v1Head[1] = 1;
    v1Best[drills::kDrillLCancel] = 20;
    vh->size = kHeadV1 + drills::kBestSlots * sizeof(u16);
    vh->checksum = storage::checksum(v1 + storage::kChecksumFrom, vh->size - storage::kChecksumFrom);
    host::card::put(kFileA, v1, vh->size);

    drills::Session& s6 = bootMenu();
    CHECK_EQ(0u, s6.cardNewer);
    CHECK_EQ(20u, s6.best[drills::kDrillLCancel]);
    CHECK_EQ(0u, drills::getPerCharBest(&s6, drills::kDrillLCancel, kGmFox));
    // Unchanged v1 boot does not write needlessly.
    writes = host::card::writes();
    returnFromMatch();
    CHECK_EQ(writes, host::card::writes());
    // Recording a per-char PB upgrades cleanly to v2 in slot B while keeping overall 20.
    drills::recordPerCharBest(&s6, drills::kDrillLCancel, kGmFox, 9);
    returnFromMatch();
    REQUIRE(host::card::has(kFileB));
    const storage::FileHeader* hB = reinterpret_cast<const storage::FileHeader*>(host::card::data(kFileB));
    CHECK_EQ(2u, hB->format);
    CHECK_EQ(6u, hB->sequence);
    drills::Session& s7 = bootMenu();
    CHECK_EQ(20u, s7.best[drills::kDrillLCancel]);
    CHECK_EQ(9u, drills::getPerCharBest(&s7, drills::kDrillLCancel, kGmFox));
    menu::bests::detach();

    // 5. Format v3 (> 2) must NEVER be clobbered by save() or resetAndSave().
    host::card::remove(kFileA);
    host::card::remove(kFileB);
    vh->format = 3;
    vh->sequence = 42;
    vh->checksum = storage::checksum(v1 + storage::kChecksumFrom, vh->size - storage::kChecksumFrom);
    host::card::put(kFileA, v1, vh->size);

    drills::Session& s8 = bootMenu();
    CHECK_EQ(1u, s8.cardNewer);
    writes = host::card::writes();
    drills::recordPerCharBest(&s8, drills::kDrillWavedash, kGmFox, 30);
    returnFromMatch();
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kFileB));
    CHECK(!menu::bests::resetAndSave(s8));
    CHECK_EQ(writes, host::card::writes());
    CHECK(!host::card::has(kFileB));
    menu::bests::detach();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
}

TEST(per_char_bests, scenario_streaks_and_pb_flush_across_edgeguard_and_5_pass_fail)
{
    drills::Session sess;
    memset(&sess, 0, sizeof(sess));
    sess.magic = drills::kSessionMagic;
    sess.version = drills::kSessionVersion;
    drills::PerCharBests table;
    drills::initPerCharBests(table);
    drills::setPerCharBests(sess, &table);

    extra::StageGeometry geom = makeBattlefieldGeom();
    main::Settings settings;
    memset(&settings, 0, sizeof(settings));
    extra::ScenarioState st;
    extra::ScenarioStepAction act;

    // --- 1. Edgeguard: KO clears increment streak & flush PB; safe landing and P1 SD reset streak ---
    extra::scenarioStateInit(st);
    extra::ScenarioConfig egCfg = makeScenarioCfg(extra::kScenarioEdgeguard);
    extra::ScenarioStepInput in = makeNeutralInput(geom);
    stepAndSync(st, egCfg, in, settings, &sess, kGmFox, act);
    CHECK_EQ(static_cast<u8>(extra::kScenarioEdgeguard), st.activePreset);
    CHECK_EQ(0u, st.scenarioStreak);
    CHECK_EQ(0u, st.scenarioBest);

    // 3 KO clears in a row for Fox
    for (int k = 1; k <= 3; k++)
    {
        CHECK(extra::scenarioRecordEdgeguardResult(st, true));
        extra::scenarioFlushPerCharBests(st, extra::kScenarioEdgeguard, &sess, kGmFox);
        CHECK_EQ(static_cast<u16>(k), st.scenarioStreak);
        CHECK_EQ(static_cast<u16>(k), st.scenarioBest);
    }
    CHECK_EQ(3u, drills::getPerCharBest(&sess, drills::kBestSlotEdgeguard, kGmFox));
    CHECK_EQ(3u, sess.best[drills::kBestSlotEdgeguard]);

    // Safe landing breaks streak, keeps PB = 3
    CHECK(!extra::scenarioRecordEdgeguardResult(st, false));
    CHECK_EQ(0u, st.scenarioStreak);
    CHECK_EQ(3u, st.scenarioBest);

    // 1 KO clear -> streak 1, then P1 SD (hmnOutOfPlay) triggers reset -> streak back to 0
    CHECK(!extra::scenarioRecordEdgeguardResult(st, true));
    CHECK_EQ(1u, st.scenarioStreak);
    in = makeNeutralInput(geom);
    in.hmnOutOfPlay = true;
    stepAndSync(st, egCfg, in, settings, &sess, kGmFox, act);
    CHECK_EQ(0u, st.scenarioStreak);
    CHECK_EQ(3u, st.scenarioBest);

    // Swap P1 Fox -> Ganondorf: flush Fox, load Ganondorf (starts clean at 0)
    extra::scenarioFlushPerCharBests(st, st.activePreset, &sess, kGmFox);
    extra::scenarioLoadPerCharBests(st, st.activePreset, &sess, kGmGanondorf);
    CHECK_EQ(0u, st.scenarioStreak);
    CHECK_EQ(0u, st.scenarioBest);
    CHECK_EQ(3u, drills::getPerCharBest(&sess, drills::kBestSlotEdgeguard, kGmFox));
    CHECK_EQ(0u, drills::getPerCharBest(&sess, drills::kBestSlotEdgeguard, kGmGanondorf));

    // --- 2. All 5 pass/fail scenarios: Shield Drop, Ledgetech, Slide-Off, Grab Defense, Multi-Hit SDI ---
    static const u8 kFive[5] = {
        extra::kScenarioShieldDrop,
        extra::kScenarioLedgetech,
        extra::kScenarioSlideOff,
        extra::kScenarioGrabDefense,
        extra::kScenarioMultiHitSdi
    };
    for (int idx = 0; idx < 5; idx++)
    {
        u8 p = kFive[idx];
        int slot = drills::scenarioBestSlot(p);
        REQUIRE(slot >= drills::kBestSlotShieldDrop && slot <= drills::kBestSlotMultiHitSdi);

        extra::scenarioStateInit(st);
        extra::ScenarioConfig cfg = makeScenarioCfg(p);
        if (p == extra::kScenarioMultiHitSdi)
        {
            cfg.sdiRoutine = 2u; // Fox D-Air multi-hit routine
            cfg.leniency = 1u;   // Normal
        }
        in = makeNeutralInput(geom);
        // Frame 0: enters scenario and triggers initial warp (resetCount 0 -> 1).
        stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
        CHECK_EQ(p, st.activePreset);
        CHECK_EQ(1u, st.resetCount);
        CHECK_EQ(0u, st.scenarioStreak);
        CHECK_EQ(0u, st.scenarioBest);

        // Two consecutive passes followed by auto-reset (must build streak 1 -> 2, NOT reset on pass auto-reset!).
        for (int rep = 1; rep <= 2; rep++)
        {
            u32 startReset = st.resetCount;
            if (p == extra::kScenarioShieldDrop)
            {
                in = makeNeutralInput(geom);
                in.hmnStatus = 0x1B; // Guard
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in.hmnStatus = 0x72; // Pass
                in.hmnEnteredPass = true;
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                // Land on floor so grace countdown runs to auto-reset.
                in = makeNeutralInput(geom);
                for (int f = 0; f < 40 && st.resetCount == startReset; f++)
                {
                    stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                }
            }
            else if (p == extra::kScenarioLedgetech)
            {
                in = makeNeutralInput(geom);
                in.hmnStatus = 0x62; // PassiveWall
                in.hmnAir = true;
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in = makeNeutralInput(geom);
                in.hmnStatus = 0x75; // CliffWait (recovers to ledge -> 24f early reset)
                for (int f = 0; f < 40 && st.resetCount == startReset; f++)
                {
                    stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                }
            }
            else if (p == extra::kScenarioSlideOff)
            {
                in = makeNeutralInput(geom);
                in.hmnAir = false;
                in.hmnAir = false;
                in.hmnStatus = 0x00;
                in.hmnX = st.slideTargetEdgeX - st.slideOutDir * 8.0f;
                in.hmnY = st.slideTargetPlatY;
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in.hmnAir = true;
                in.hmnStatus = 0x45; // DamageFly
                in.hmnHitstun = 18;
                in.hmnX = st.slideTargetEdgeX + st.slideOutDir * 2.0f;
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in.hmnStatus = 0x0E; // Fall (genuine slide-off past lip while in hitstun!)
                in.hmnEnteredFall = true;
                in.hmnHitstun = 10;
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in = makeNeutralInput(geom);
                for (int f = 0; f < 100 && st.resetCount == startReset; f++)
                {
                    stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                }
            }
            else if (p == extra::kScenarioGrabDefense)
            {
                in = makeNeutralInput(geom);
                in.hmnStatus = 0x3E; // CaptureWait
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in.hmnStatus = 0x40; // CaptureCut
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in = makeNeutralInput(geom);
                for (int f = 0; f < 40 && st.resetCount == startReset; f++)
                {
                    stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                }
            }
            else if (p == extra::kScenarioMultiHitSdi)
            {
                cfg.sdiRoutine = 2u; // Fox D-Air multi-hit routine
                cfg.leniency = 1u;   // Normal
                in = makeNeutralInput(geom);
                in.hmnHitlag = 4;
                in.hmnDamageHitlag = true;
                in.hmnHitstun = 10;
                in.hmnActionable = false;
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in.hmnHitlag = 3;
                in.hmnX += 3.0f;
                stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                in.hmnHitlag = 0;
                in.hmnDamageHitlag = false;
                in.hmnHitstun = 0;
                in.hmnActionable = true;
                for (int f = 0; f < 40 && st.resetCount == startReset; f++)
                {
                    stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
                }
            }
            CHECK_EQ(startReset + 1u, st.resetCount);
            CHECK_EQ(static_cast<u16>(rep), st.scenarioStreak);
            CHECK_EQ(static_cast<u16>(rep), st.scenarioBest);
            CHECK_EQ(static_cast<u16>(rep), drills::getPerCharBest(&sess, slot, kGmFox));
            CHECK_EQ(0u, drills::getPerCharBest(&sess, slot, kGmGanondorf));
        }

        // Fail rep 3 (out-of-play reset without passing) resets scenarioStreak -> 0, preserves PB = 2.
        u32 beforeFail = st.resetCount;
        in = makeNeutralInput(geom);
        in.hmnOutOfPlay = true;
        stepAndSync(st, cfg, in, settings, &sess, kGmFox, act);
        CHECK_EQ(beforeFail + 1u, st.resetCount);
        CHECK_EQ(0u, st.scenarioStreak);
        CHECK_EQ(2u, st.scenarioBest);
        CHECK_EQ(2u, drills::getPerCharBest(&sess, slot, kGmFox));
        CHECK_EQ(2u, sess.best[slot]);
    }
}

TEST(bests_per_char, btt_rev3_migration_and_separate_30s_60s_lossless_persistence)
{
    host::card::reset();
    menu::bests::detach();
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session& s0 = *menu::attachSession(block);

    // Write a valid rev-2 bests file with legacy raw slot-17 score 25200 (Fox),
    // then reboot and verify rev-3 auto-migration converts 25200 -> 252 (displays 25200)
    // and keeps Timed 30s (slot 25) independent with >65,535 lossless scores.
    drills::recordPerCharBest(&s0, drills::kBestSlotBreakTargets, 0x07, 25200u);
    drills::recordPerCharBest(&s0, drills::kDrillLedgedash, 0x07, 14u);
    menu::attachSession(block);
    for (int i = 0; i < 4; i++) menu::bests::update();
    REQUIRE(host::card::has("bests-a.bin"));
    storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(host::card::data("bests-a.bin"));
    u16* revPtr = reinterpret_cast<u16*>(host::card::data("bests-a.bin") + sizeof(storage::FileHeader) + 2);
    *revPtr = 2;
    h->checksum = storage::checksum(host::card::data("bests-a.bin") + storage::kChecksumFrom,
                                    h->size - storage::kChecksumFrom);

    menu::bests::detach();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session& s1 = *menu::attachSession(block);
    CHECK_EQ(252u, static_cast<u32>(drills::getPerCharBest(&s1, drills::kBestSlotBreakTargets, 0x07)));
    CHECK_EQ(25200u, drills::unpackBestDisplayValue(drills::kBestSlotBreakTargets, s1.best[drills::kBestSlotBreakTargets]));
    CHECK_EQ(0u, static_cast<u32>(drills::getPerCharBest(&s1, drills::kBestSlotBreakTargets30, 0x07)));
    CHECK_EQ(14u, static_cast<u32>(drills::getPerCharBest(&s1, drills::kDrillLedgedash, 0x07)));

    // Record >65,535 Timed 60s score (104,800) and distinct Timed 30s score (41,200),
    // save to card (upgrades to rev 3), reboot, and verify lossless round-trip.
    drills::recordPerCharBest(&s1, drills::kBestSlotBreakTargets, 0x07, drills::packBreakTargetsBest(104800u));
    drills::recordPerCharBest(&s1, drills::kBestSlotBreakTargets30, 0x07, drills::packBreakTargetsBest(41200u));
    menu::attachSession(block);
    for (int i = 0; i < 4; i++) menu::bests::update();

    menu::bests::detach();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session& s2 = *menu::attachSession(block);
    CHECK_EQ(104800u, drills::unpackBestDisplayValue(drills::kBestSlotBreakTargets,
                                                     drills::getPerCharBest(&s2, drills::kBestSlotBreakTargets, 0x07)));
    CHECK_EQ(41200u, drills::unpackBestDisplayValue(drills::kBestSlotBreakTargets30,
                                                    drills::getPerCharBest(&s2, drills::kBestSlotBreakTargets30, 0x07)));
    menu::bests::detach();
}

TEST(bests_per_char, last_mode_sd_roundtrip_and_preserved_across_reset_bests)
{
    host::card::reset();
    menu::bests::detach();
    u8* block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session& s0 = *menu::attachSession(block);
    CHECK_EQ(0u, static_cast<unsigned>(s0.lastMode));
    CHECK_EQ(0u, static_cast<unsigned>(s0.page));
    CHECK_EQ(0u, static_cast<unsigned>(s0.row));

    // Save last launched mode (Page 2, Row 3) to SD without any PBs.
    s0.lastMode = drills::packLastMode(2u, 3u);
    menu::bests::save(s0);
    for (int i = 0; i < 4; i++) menu::bests::update();
    REQUIRE(host::card::has("bests-a.bin"));
    menu::bests::detach();

    // Cold boot: restores page 2, row 3 directly from bests-a.bin HeadV2::lastMode.
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session& s1 = *menu::attachSession(block);
    CHECK_EQ(2u, static_cast<unsigned>(s1.page));
    CHECK_EQ(3u, static_cast<unsigned>(s1.row));
    CHECK_EQ(drills::packLastMode(2u, 3u), s1.lastMode);
    CHECK_EQ(drills::packLastMode(2u, 3u), s1.cardLastMode);

    // Reset Personal Bests keeps lastMode intact across reboot.
    drills::recordPerCharBest(&s1, drills::kDrillWavedash, 0x07, 12u);
    CHECK(menu::bests::resetAndSave(s1));
    for (int i = 0; i < 4; i++) menu::bests::update();
    menu::bests::detach();

    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session& s2 = *menu::attachSession(block);
    CHECK_EQ(0u, static_cast<unsigned>(s2.best[drills::kDrillWavedash]));
    CHECK_EQ(2u, static_cast<unsigned>(s2.page));
    CHECK_EQ(3u, static_cast<unsigned>(s2.row));
    menu::bests::detach();
}
} // namespace bests_char_unit
