// Property-based tests turning historical storage, migration, binary parser,
// per-character bests, and RLE recording slot bugs (B1-B10) into randomized
// and exhaustive executable invariants against the real C++03 mod sources.
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include <sr/sr_common.h>
#include <string.h>

#include "extra/break_targets_core.h"
#include "extra/ui_assets_core.h"
#include "host/card.h"
#include "host/fakes.h"
#include "host/log.h"
#include "host/mem.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/cpu/lab_data.h"
#include "main/record/slots.h"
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
#include "menu/bests_file.h"
#include "menu/quick_setup.h"
#include "menu/session.h"
#include "shared/drill_session.h"
#include "shared/game/mem.h"
#include "shared/game/pad_map.h"
#include "shared/per_char_bests.h"
#include "stub/packed_file.h"

using namespace tm;
using host::prop::Rng;

namespace {
    const char kFileA[] = "settings-a.bin";
    const char kFileB[] = "settings-b.bin";
    const char kBestsA[] = "bests-a.bin";
    const char kBestsB[] = "bests-b.bin";
    const u32 kBestsMagic = 0x544D4246u;

    void cleanCardFlags()
    {
        host::card::setDelay(0);
        host::card::setLocked(false);
        host::card::setFull(false);
        host::card::setShortRead(0);
        host::card::setReadStatus(0, 0, false);
    }

    void drainAllDrivers()
    {
        cleanCardFlags();
        for (int i = 0; i < 6; i++)
        {
            storage::onRender(host::fakes::match());
            menu::bests::update();
        }
        storage::detach();
        menu::bests::detach();
    }

    u8* bootMatchFresh()
    {
        storage::detach();
        host::log::clear();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);
        storage::attach(block);
        return block;
    }

    void tickMatch(int n = 4)
    {
        for (int i = 0; i < n; i++)
        {
            storage::onRender(host::fakes::match());
        }
    }

    void resealBuf(u8* buf, u32 size)
    {
        storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(buf);
        h->checksum = storage::checksum(buf + storage::kChecksumFrom, size - storage::kChecksumFrom);
    }

    void putBe16(u8* p, u16 v)
    {
        p[0] = static_cast<u8>((v >> 8) & 0xFFu);
        p[1] = static_cast<u8>(v & 0xFFu);
    }

    void putBe32(u8* p, u32 v)
    {
        p[0] = static_cast<u8>((v >> 24) & 0xFFu);
        p[1] = static_cast<u8>((v >> 16) & 0xFFu);
        p[2] = static_cast<u8>((v >> 8) & 0xFFu);
        p[3] = static_cast<u8>(v & 0xFFu);
    }

    void makeDefaultSettings(main::Settings& out)
    {
        u8* tmp = host::fakes::block();
        memset(tmp, 0, iface::kSettingsBlockSize);
        main::loadSettings(tmp);
        out = main::settings();
    }

    // Build a valid serialized settings file from a Settings struct.
    u32 buildSettingsFile(const main::Settings& s, u32 seq, u32 areaMask, u16 layout, u8* out, u32 cap)
    {
        memset(out, 0, cap);
        storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(out);
        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(out + sizeof(storage::FileHeader));
        u32 tableOff = sizeof(storage::FileHeader) + sizeof(storage::SettingsHead);
        u16 areaCount = 0u;
        u32 written = storage::writeAreas(out + tableOff, cap - tableOff, tableOff,
                                          reinterpret_cast<const u8*>(&s), areaMask, areaCount);
        if (written == 0u)
        {
            return 0u;
        }
        sh->areaCount = areaCount;
        sh->layout = layout;
        sh->reserved = 0u;
        u32 total = tableOff + written;
        h->magic = storage::kSettingsMagic;
        h->format = storage::kSettingsFormat;
        h->headerSize = sizeof(storage::FileHeader);
        h->size = total;
        h->sequence = seq;
        resealBuf(out, total);
        return total;
    }

    void makeSettingsCardVariant(Rng& rng, int kind, u32 seq, u8* buf, u32& outSize, bool& expectNewer)
    {
        expectNewer = false;
        if (kind == 0)
        {
            outSize = 0u;
            return;
        }
        if (kind == 1)
        {
            main::Settings s;
            makeDefaultSettings(s);
            s.general.cameraMode = static_cast<u8>(rng.u32Range(0u, 2u));
            s.osd.wavedash = static_cast<u8>(rng.u32Range(0u, 1u));
            s.general.comboCounter = static_cast<u8>(rng.u32Range(0u, 1u));
            outSize = buildSettingsFile(s, seq, storage::kAllAreas, main::kSettingsVersion, buf, 2048u);
            return;
        }
        if (kind == 2)
        {
            // Valid future format <= kSettingsFileCap.
            u32 sz = rng.u32Range(sizeof(storage::FileHeader) + 32u, storage::kSettingsFileCap);
            sz &= ~3u;
            rng.fillBytes(buf, sz);
            storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(buf);
            h->magic = storage::kSettingsMagic;
            h->format = static_cast<u16>(storage::kSettingsFormat + rng.u32Range(1u, 10u));
            h->headerSize = sizeof(storage::FileHeader);
            h->size = sz;
            h->sequence = seq;
            resealBuf(buf, sz);
            outSize = sz;
            expectNewer = true;
            return;
        }
        if (kind == 3)
        {
            // Valid oversized future format > kSettingsFileCap (B2).
            u32 sz = storage::kSettingsFileCap + rng.u32Range(32u, 512u);
            sz = (sz + 31u) & ~31u;
            rng.fillBytes(buf, sz);
            storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(buf);
            h->magic = storage::kSettingsMagic;
            h->format = static_cast<u16>(storage::kSettingsFormat + rng.u32Range(1u, 10u));
            h->headerSize = sizeof(storage::FileHeader);
            h->size = sz;
            h->sequence = seq;
            resealBuf(buf, sz);
            outSize = sz;
            expectNewer = true;
            return;
        }
        if (kind == 4)
        {
            // Truncated oversized future format: on-card bytes < h->size -> corrupt, NOT kNewer.
            u32 claimed = storage::kSettingsFileCap + 256u;
            u32 onCard = sizeof(storage::FileHeader) + rng.u32Range(8u, 128u);
            rng.fillBytes(buf, onCard);
            storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(buf);
            h->magic = storage::kSettingsMagic;
            h->format = static_cast<u16>(storage::kSettingsFormat + 2u);
            h->headerSize = sizeof(storage::FileHeader);
            h->size = claimed;
            h->sequence = seq;
            h->checksum = 0x12345678u;
            outSize = onCard;
            expectNewer = false;
            return;
        }
        // kind == 5: future format <= kSettingsFileCap with corrupted CRC (B3) -> corrupt, NOT kNewer.
        u32 sz = sizeof(storage::FileHeader) + 64u;
        rng.fillBytes(buf, sz);
        storage::FileHeader* h = reinterpret_cast<storage::FileHeader*>(buf);
        h->magic = storage::kSettingsMagic;
        h->format = static_cast<u16>(storage::kSettingsFormat + 2u);
        h->headerSize = sizeof(storage::FileHeader);
        h->size = sz;
        h->sequence = seq;
        resealBuf(buf, sz);
        buf[storage::kChecksumFrom + (rng.next() % (sz - storage::kChecksumFrom))] ^= 0x01u;
        outSize = sz;
        expectNewer = false;
    }

    bool sameFloatBits(float a, float b)
    {
        u32 ba = 0u, bb = 0u;
        memcpy(&ba, &a, sizeof(ba));
        memcpy(&bb, &b, sizeof(bb));
        return ba == bb;
    }

    bool sameInputBits(const record::Input& a, const record::Input& b)
    {
        return a.buttons == b.buttons && a.press == b.press && sameFloatBits(a.x, b.x) && sameFloatBits(a.y, b.y)
               && sameFloatBits(a.cx, b.cx) && sameFloatBits(a.cy, b.cy) && sameFloatBits(a.l, b.l)
               && sameFloatBits(a.r, b.r);
    }

    // Minimal valid LZ77 (0x10 header) compressor for streaming chunk equivalence tests.
    u32 compressLz77(const u8* raw, u32 rawLen, u8* out, u32 outCap)
    {
        if (outCap < 4u)
        {
            return 0u;
        }
        out[0] = 0x10u;
        out[1] = static_cast<u8>(rawLen & 0xFFu);
        out[2] = static_cast<u8>((rawLen >> 8) & 0xFFu);
        out[3] = static_cast<u8>((rawLen >> 16) & 0xFFu);
        u32 op = 4u;
        u32 ip = 0u;
        while (ip < rawLen)
        {
            if (op >= outCap)
            {
                return 0u;
            }
            u32 flagPos = op++;
            u8 flags = 0u;
            for (int bit = 0; bit < 8 && ip < rawLen; bit++)
            {
                u32 bestLen = 0u;
                u32 bestDisp = 0u;
                u32 backMax = ip < 256u ? ip : 256u;
                for (u32 d = 1u; d <= backMax; d++)
                {
                    u32 ml = 0u;
                    while (ml < 18u && ip + ml < rawLen && raw[ip - d + ml] == raw[ip + ml])
                    {
                        ml++;
                    }
                    if (ml >= 3u && ml > bestLen)
                    {
                        bestLen = ml;
                        bestDisp = d;
                        if (ml == 18u)
                        {
                            break;
                        }
                    }
                }
                if (bestLen >= 3u)
                {
                    if (op + 2u > outCap)
                    {
                        return 0u;
                    }
                    flags |= static_cast<u8>(0x80u >> bit);
                    u32 dm1 = bestDisp - 1u;
                    out[op++] = static_cast<u8>(((bestLen - 3u) << 4) | ((dm1 >> 8) & 0x0Fu));
                    out[op++] = static_cast<u8>(dm1 & 0xFFu);
                    ip += bestLen;
                }
                else
                {
                    if (op + 1u > outCap)
                    {
                        return 0u;
                    }
                    out[op++] = raw[ip++];
                }
            }
            out[flagPos] = flags;
        }
        return op;
    }
}

// B1, B3, B4: Randomized dual-slot async state machine with queued second saves,
// kBusy timeouts, locked/full/short-read fault injection, and detach/reboot cycles.
TEST(prop_storage, dual_slot_state_machine_and_detach_flush)
{
    Rng rng(0x51A7E001u);
    static const int kDelays[] = {0, 1, 2, 4};

    for (int trial = 0; trial < 45; trial++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        host::card::reset();
        drainAllDrivers();

        bootMatchFresh();

        int steps = rng.intRange(8, 22);
        u8 monoDelay = 11u;
        for (int s = 0; s < steps; s++)
        {
            int op = rng.intRange(0, 4);
            if (op == 0)
            {
                int delay = kDelays[rng.u32Range(0u, 3u)];
                bool locked = rng.coin(15u);
                bool full = !locked && rng.coin(15u);
                host::card::setDelay(delay);
                host::card::setLocked(locked);
                host::card::setFull(full);

                u8 cam = static_cast<u8>(rng.u32Range(0u, 2u));
                u8 wd = static_cast<u8>(rng.u32Range(0u, 1u));
                u8 cc = static_cast<u8>(rng.u32Range(0u, 1u));
                main::settings().general.cameraMode = cam;
                main::settings().osd.wavedash = wd;
                main::settings().general.comboCounter = cc;
                storage::settingsMenuClosed();

                if (rng.coin(45u))
                {
                    tickMatch(rng.intRange(0, 2));
                    main::settings().general.cameraMode = static_cast<u8>(rng.u32Range(0u, 2u));
                    main::settings().osd.wavedash = static_cast<u8>(rng.u32Range(0u, 1u));
                    main::settings().general.comboCounter = static_cast<u8>(rng.u32Range(0u, 1u));
                    storage::settingsMenuClosed();
                }

                tickMatch(delay * 4 + 8);
            }
            else if (op == 1)
            {
                tickMatch(rng.intRange(1, 5));
            }
            else if (op == 2)
            {
                // Clean flush + detach + cold reboot + durability check.
                cleanCardFlags();
                tickMatch(8);
                u8 cam = static_cast<u8>(rng.u32Range(0u, 2u));
                u8 wd = static_cast<u8>(rng.u32Range(0u, 1u));
                u8 cc = static_cast<u8>(rng.u32Range(0u, 1u));
                monoDelay = static_cast<u8>(11u + ((monoDelay - 10u) % 45u));
                main::settings().general.cameraMode = cam;
                main::settings().osd.wavedash = wd;
                main::settings().general.comboCounter = cc;
                main::settings().controls.advanceDelay = monoDelay;
                storage::settingsMenuClosed();
                storage::detach();

                if (rng.coin(25u))
                {
                    host::card::setShortRead(rng.intRange(1, 2));
                    bootMatchFresh();
                    cleanCardFlags();
                    storage::detach();
                }
                bootMatchFresh();
                CHECK(host::card::has(kFileA) || host::card::has(kFileB));
                CHECK_EQ(0, static_cast<int>(main::settings().general.cameraMode)); // session-only
                CHECK_EQ(static_cast<int>(wd), static_cast<int>(main::settings().osd.wavedash));
                CHECK_EQ(static_cast<int>(cc), static_cast<int>(main::settings().general.comboCounter));
                CHECK_EQ(static_cast<int>(monoDelay), static_cast<int>(main::settings().controls.advanceDelay));
            }
            else if (op == 3)
            {
                // Double settingsMenuClosed with delay=1 and immediate detach() (B1 s_again flush).
                cleanCardFlags();
                tickMatch(6);
                host::card::setDelay(1);
                monoDelay = static_cast<u8>(11u + ((monoDelay - 10u) % 45u));
                main::settings().controls.advanceDelay = monoDelay;
                storage::settingsMenuClosed();
                u8 cam2 = static_cast<u8>(rng.u32Range(0u, 2u));
                u8 wd2 = static_cast<u8>(rng.u32Range(0u, 1u));
                u8 cc2 = static_cast<u8>(rng.u32Range(0u, 1u));
                monoDelay = static_cast<u8>(11u + ((monoDelay - 10u) % 45u));
                main::settings().general.cameraMode = cam2;
                main::settings().osd.wavedash = wd2;
                main::settings().general.comboCounter = cc2;
                main::settings().controls.advanceDelay = monoDelay;
                storage::settingsMenuClosed();
                storage::detach();
                cleanCardFlags();
                bootMatchFresh();
                CHECK_EQ(0, static_cast<int>(main::settings().general.cameraMode)); // session-only
                CHECK_EQ(static_cast<int>(wd2), static_cast<int>(main::settings().osd.wavedash));
                CHECK_EQ(static_cast<int>(cc2), static_cast<int>(main::settings().general.comboCounter));
                CHECK_EQ(static_cast<int>(monoDelay), static_cast<int>(main::settings().controls.advanceDelay));
            }
            else
            {
                // Read status fault matching real Wii readSDFile semantics (status 2 frees buf, 1/3 do not).
                cleanCardFlags();
                tickMatch(6);
                storage::detach();
                int st = rng.intRange(1, 3);
                host::card::setReadStatus(1, st, st == 2);
                bootMatchFresh();
                cleanCardFlags();
            }
        }

        drainAllDrivers();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    }

    // Explicit kBusy DMA timeout safety (B1/B3/B4): while a 3010-poll write job
    // is stale, detach retains the in-flight DMA buffer (preventing UAF) and
    // new saves do NOT start an overlapping SD write until the job drains.
    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
    bootMatchFresh();
    // Let mkdir finish synchronously (delay=0), then stall the write job (delay=3010).
    host::card::setDelay(0);
    main::settings().general.diDisplay = 1;
    storage::settingsMenuClosed();
    host::card::setDelay(3010);
    tickMatch(1); // completes kFolder and starts stalled kWrite
    int writesAtBusy = host::card::writes();
    CHECK_EQ(1, writesAtBusy);
    storage::detach();
    host::card::setDelay(0);
    bootMatchFresh();
    main::settings().general.ledgeMaxFrames = 44;
    storage::settingsMenuClosed();
    tickMatch(4);
    // While s_jobStale is active, no overlapping SD write may start (s_again queues it).
    CHECK_EQ(writesAtBusy, host::card::writes());
    // Drain the remaining polls so s_jobStale clears and the queued save flushes.
    tickMatch(20);
    CHECK_EQ(writesAtBusy + 1, host::card::writes());
    main::settings().controls.advanceDelay = 47;
    storage::settingsMenuClosed();
    tickMatch(6);
    CHECK_EQ(writesAtBusy + 2, host::card::writes());
    storage::detach();

    // Deterministic regression (caught by seed 0x1337C0DE): valid slot A (seq >= 1)
    // + corrupt slot B (e.g. SD full torn write), then transient read error on slot A
    // at boot, followed by a clean save -> must overwrite unread slot A so stale A
    // cannot shadow the new sequence-1 save on the next clean reboot.
    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
    bootMatchFresh();
    main::settings().controls.advanceDelay = 17;
    storage::settingsMenuClosed();
    storage::detach();
    host::card::setFull(true);
    bootMatchFresh();
    main::settings().controls.advanceDelay = 19;
    storage::settingsMenuClosed();
    storage::detach(); // leaves torn/corrupt settings-b.bin while settings-a.bin holds seq 1 (delay 17)
    cleanCardFlags();
    host::card::setReadStatus(1, 2, true); // transient read failure on settings-a.bin
    bootMatchFresh();
    cleanCardFlags();
    main::settings().controls.advanceDelay = 23;
    storage::settingsMenuClosed();
    storage::detach();
    bootMatchFresh();
    CHECK_EQ(23, static_cast<int>(main::settings().controls.advanceDelay));
    storage::detach();

    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
}

// B2, B3: Dual-slot future-format (<= cap and oversized > cap), corrupt CRC,
// truncated future file, and 32-bit sequence wraparound non-clobber property.
TEST(prop_storage, future_format_and_sequence_wrap_protection)
{
    Rng rng(0xF070E002u);
    static u8 bufA[4608];
    static u8 bufB[4608];

    CHECK_EQ(1u, storage::nextSequence(0u));
    CHECK_EQ(1u, storage::nextSequence(0xFFFFFFFFu));
    CHECK(storage::sequenceNewer(1u, 0xFFFFFFFFu));
    CHECK(!storage::sequenceNewer(0xFFFFFFFFu, 1u));
    for (int i = 0; i < 200; i++)
    {
        u32 s = rng.edgeSequence();
        u32 next = storage::nextSequence(s);
        CHECK(next != 0u);
        CHECK(storage::sequenceNewer(next, s));
        CHECK(!storage::sequenceNewer(s, next));
    }

    for (int trial = 0; trial < 120; trial++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        host::card::reset();
        drainAllDrivers();

        int kindA = rng.intRange(0, 5);
        int kindB = rng.intRange(0, 5);
        u32 seqBase = rng.edgeSequence();
        u32 seqA = seqBase;
        u32 seqB = rng.coin(50u) ? storage::nextSequence(seqBase) : seqBase;
        if (rng.coin(50u))
        {
            u32 tmp = seqA;
            seqA = seqB;
            seqB = tmp;
        }

        u32 szA = 0u, szB = 0u;
        bool newerA = false, newerB = false;
        makeSettingsCardVariant(rng, kindA, seqA, bufA, szA, newerA);
        makeSettingsCardVariant(rng, kindB, seqB, bufB, szB, newerB);
        if (szA > 0u)
        {
            host::card::put(kFileA, bufA, szA);
        }
        if (szB > 0u)
        {
            host::card::put(kFileB, bufB, szB);
        }

        u8* block = bootMatchFresh();
        storage::State* st = storage::blockState(block);
        REQUIRE(st != NULL);

        bool usableA = (kindA == 1) || newerA;
        bool usableB = (kindB == 1) || newerB;

        bool expectNewerWinner = false;
        u32 expectSeq = 0u;
        if (usableA && usableB)
        {
            if (seqA == seqB || storage::sequenceNewer(seqA, seqB))
            {
                expectNewerWinner = newerA;
                expectSeq = seqA;
            }
            else
            {
                expectNewerWinner = newerB;
                expectSeq = seqB;
            }
        }
        else if (usableA)
        {
            expectNewerWinner = newerA;
            expectSeq = seqA;
        }
        else if (usableB)
        {
            expectNewerWinner = newerB;
            expectSeq = seqB;
        }

        CHECK_EQ(expectNewerWinner ? 1 : 0, static_cast<int>(st->newerOnCard));
        if (usableA || usableB)
        {
            CHECK_EQ(expectSeq, st->sequence);
        }

        if (expectNewerWinner)
        {
            int writesBefore = host::card::writes();
            main::settings().general.cameraMode = 2;
            main::settings().osd.wavedash = 1;
            storage::settingsMenuClosed();
            tickMatch(6);
            CHECK_EQ(writesBefore, host::card::writes());
            if (szA > 0u)
            {
                CHECK(host::card::has(kFileA));
                CHECK_EQ(0, memcmp(host::card::data(kFileA), bufA, szA));
            }
            if (szB > 0u)
            {
                CHECK(host::card::has(kFileB));
                CHECK_EQ(0, memcmp(host::card::data(kFileB), bufB, szB));
            }
        }

        storage::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    }

    // Bests dual-slot oversized future-format protection across 40 trials.
    for (int trial = 0; trial < 40; trial++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        host::card::reset();
        drainAllDrivers();

        u32 bigSz = 4096u + rng.u32Range(32u, 384u);
        bigSz = (bigSz + 31u) & ~31u;
        rng.fillBytes(bufA, bigSz);
        storage::FileHeader* bh = reinterpret_cast<storage::FileHeader*>(bufA);
        bh->magic = kBestsMagic;
        bh->format = static_cast<u16>(3u + rng.u32Range(0u, 5u));
        bh->headerSize = sizeof(storage::FileHeader);
        bh->size = bigSz;
        bh->sequence = rng.edgeSequence();
        resealBuf(bufA, bigSz);

        const char* slotName = rng.coin(50u) ? kBestsA : kBestsB;
        host::card::put(slotName, bufA, bigSz);

        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        drills::Session* sess = menu::attachSession(block);
        REQUIRE(sess != NULL);
        CHECK_EQ(1, static_cast<int>(sess->cardNewer));
        CHECK_EQ(bh->sequence, sess->cardSequence);

        int writesBefore = host::card::writes();
        sess->best[3] = 77;
        menu::attachSession(block);
        for (int i = 0; i < 4; i++)
        {
            menu::bests::update();
        }
        menu::bests::detach();
        CHECK_EQ(writesBefore, host::card::writes());
        CHECK_EQ(0, memcmp(host::card::data(slotName), bufA, bigSz));
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::MenuInstance));
    }

    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
}

// B6: Area table migration, truncation, generation mismatch, sanitize/clamp idempotence,
// and exact save->reload round-trip modulo kSessionOnly.
TEST(prop_storage, areas_migration_and_sanitize_idempotence)
{
    Rng rng(0xA4EA5003u);

    // 1. sanitizeSettings + clampSettings idempotence on 200 raw byte-fuzzed Settings.
    for (int trial = 0; trial < 200; trial++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);

        main::Settings& s = main::settings();
        u8 raw[sizeof(main::Settings)];
        rng.fillBytes(raw, sizeof(raw));
        memcpy(&s, raw, sizeof(raw));
        s.magic = main::kSettingsMagic;
        s.version = main::kSettingsVersion;
        s.size = sizeof(main::Settings);

        ui::clampSettings();
        main::sanitizeSettings(s);

        main::Settings once = s;

        ui::clampSettings();
        main::sanitizeSettings(s);

        CHECK_EQ(0, memcmp(&once, &s, sizeof(main::Settings)));
    }

    // 2. Arbitrary area subsets, truncated used, wrong generations, layout variations.
    static u8 fileBuf[2048];
    main::Settings def;
    makeDefaultSettings(def);

    for (int trial = 0; trial < 120; trial++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        host::card::reset();
        drainAllDrivers();

        main::Settings src = def;
        src.general.cameraMode = static_cast<u8>(rng.u32Range(0u, 2u));
        src.general.comboCounter = static_cast<u8>(rng.u32Range(0u, 1u));
        src.osd.wavedash = static_cast<u8>(rng.u32Range(0u, 1u));
        src.osd.lCancel = static_cast<u8>(rng.u32Range(0u, 1u));
        src.controls.advanceButton = static_cast<u8>(rng.u32Range(0u, 3u));
        src.controls.advanceDelay = static_cast<u8>(rng.u32Range(10u, 60u));
        src.comboTrainer.resetTarget = static_cast<u8>(rng.u32Range(0u, main::kComboResetTargetCount - 1u));

        u32 mask = storage::areaBit(storage::kAreaControls);
        for (int id = storage::kAreaGeneral; id <= storage::kAreaLast; id++)
        {
            if (rng.coin(70u))
            {
                mask |= storage::areaBit(id);
            }
        }
        u16 layout = static_cast<u16>(rng.coin(85u) ? main::kSettingsVersion : rng.u32Range(1u, 3u));
        u32 sz = buildSettingsFile(src, 5u, mask, layout, fileBuf, sizeof(fileBuf));
        REQUIRE(sz > 0u);

        storage::SettingsHead* sh = reinterpret_cast<storage::SettingsHead*>(fileBuf + sizeof(storage::FileHeader));
        storage::AreaEntry* entries =
            reinterpret_cast<storage::AreaEntry*>(fileBuf + sizeof(storage::FileHeader) + sizeof(storage::SettingsHead));
        bool brokeComboGen = false;
        for (u32 i = 0; i < sh->areaCount; i++)
        {
            if (entries[i].id == storage::kAreaComboTrainer && rng.coin(50u))
            {
                entries[i].generation = static_cast<u8>(rng.u32Range(1u, 2u));
                brokeComboGen = true;
            }
            else if (entries[i].id == storage::kAreaGeneral && rng.coin(40u))
            {
                entries[i].used = 15u; // silent growth 15 -> 16
            }
        }
        resealBuf(fileBuf, sz);
        host::card::put(kFileA, fileBuf, sz);

        bootMatchFresh();
        if (layout == main::kSettingsVersion)
        {
            CHECK_EQ(static_cast<int>(src.controls.advanceButton),
                     static_cast<int>(main::settings().controls.advanceButton));
            CHECK_EQ(static_cast<int>(src.controls.advanceDelay),
                     static_cast<int>(main::settings().controls.advanceDelay));
            if (brokeComboGen)
            {
                CHECK_EQ(static_cast<int>(def.comboTrainer.resetTarget),
                         static_cast<int>(main::settings().comboTrainer.resetTarget));
            }
            u8 nextCam = static_cast<u8>((main::settings().general.cameraMode + 1u) % 3u);
            u8 nextCc = static_cast<u8>(main::settings().general.comboCounter ^ 1u);
            main::settings().general.cameraMode = nextCam;
            main::settings().general.comboCounter = nextCc;
            storage::settingsMenuClosed();
            tickMatch(6);
            storage::detach();
            bootMatchFresh();
            CHECK_EQ(0, static_cast<int>(main::settings().general.cameraMode)); // session-only
            CHECK_EQ(static_cast<int>(nextCc), static_cast<int>(main::settings().general.comboCounter));
        }

        storage::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    }

    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
}

// B5, B7, B8: Adversarial fuzzing of binary parsers: BRRES/TEX0/PLT0, TMPK packed
// header/entries, ARC entry-1 wraparound, chunked streaming LZ77, .tmr import, and isRam.
TEST(prop_storage, binary_parsers_adversarial_tmr_brres_tmpk_arc_lz77)
{
    Rng rng(0xB1A5E004u);

    // 1. game::isRam exact MEM1 + MEM2 (excluding IOS/Starlet >= 0x93600000) boundary property (B7).
    static const u32 kRamProbes[] = {
        0x00000000u, 0x7FFFFFFFu, 0x80000000u, 0x80000004u, 0x817FFFFCu, 0x817FFFFFu,
        0x81800000u, 0x8FFFFFFFu, 0x90000000u, 0x935FFFFCu, 0x935FFFFFu, 0x93600000u,
        0x93FFFFFFu, 0xC0000000u, 0xFFFFFFFFu
    };
    for (u32 i = 0; i < sizeof(kRamProbes) / sizeof(kRamProbes[0]); i++)
    {
        u32 a = kRamProbes[i];
        bool inMem1 = (a >= 0x80000000u && a < 0x81800000u);
        bool inMem2 = (a >= 0x90000000u && a < 0x93600000u);
        bool inArena = host::mem::inArena(a);
        CHECK_EQ(inMem1 || inMem2 || inArena, game::isRam(reinterpret_cast<const void*>(a)));
    }

    // 2. TMPK packed::inspect adversarial fuzz (B7).
    static u8 tmpk[512];
    for (int trial = 0; trial < 250; trial++)
    {
        u32 sz = rng.u32Range(0u, sizeof(tmpk));
        rng.fillBytes(tmpk, sz);
        if (sz >= packed::kTrailerSize && rng.coin(70u))
        {
            packed::Trailer tr;
            memcpy(&tr, tmpk + sz - packed::kTrailerSize, sizeof(tr));
            tr.magic = packed::kTrailerMagic;
            tr.format = rng.coin(85u) ? static_cast<u32>(packed::kFormatVersion) : rng.u32Range(0u, 5u);
            tr.count = rng.u32Range(0u, 16u);
            tr.tableOffset = rng.coin(50u) ? (rng.u32Range(0u, sz) & ~3u) : rng.next();
            memcpy(tmpk + sz - packed::kTrailerSize, &tr, sizeof(tr));
        }
        packed::Image images[packed::kMaxModules];
        u32 count = 0u;
        const char* err = packed::inspect(tmpk, sz, images, count);
        if (err == NULL)
        {
            CHECK_EQ(0u, sz & 31u);
            CHECK(count <= packed::kMaxModules);
            for (u32 m = 0; m < count; m++)
            {
                if (images[m].rejected == NULL)
                {
                    CHECK_EQ(0u, images[m].offset & 31u);
                    CHECK_EQ(0u, images[m].size & 31u);
                    CHECK(images[m].offset <= sz);
                    CHECK(images[m].size <= sz - images[m].offset);
                }
            }
        }
    }

    // 3. BRRES / TEX0 / PLT0 adversarial parser fuzz (B7: 32-byte alignment + zero OOB).
    static u8 brres[512];
    for (int trial = 0; trial < 250; trial++)
    {
        u32 sz = rng.u32Range(0u, sizeof(brres));
        rng.fillBytes(brres, sz);
        if (sz >= 0x40u && rng.coin(60u))
        {
            putBe32(brres + 0x00, 0x62726573u);
            putBe16(brres + 0x04, 0xFEFFu);
            putBe32(brres + 0x08, rng.coin(80u) ? sz : rng.next());
            putBe16(brres + 0x0C, static_cast<u16>(rng.coin(80u) ? 0x10u : rng.u32Range(0u, 128u)));
            if (sz >= 0x20u)
            {
                putBe32(brres + 0x10, 0x726F6F74u);
            }
        }
        extra::BrresView view;
        if (extra::brresOpen(brres, sz, view))
        {
            CHECK(view.fileSize <= sz);
            CHECK(view.rootDictOff < view.fileSize);
            u32 dummyOff = 0u;
            extra::brresDictLookup(view, view.rootDictOff, "Textures(NW4R)", dummyOff);
            extra::CiAsset asset;
            if (extra::brresFindCiAsset(view, "test", asset))
            {
                CHECK_EQ(0u, reinterpret_cast<u32>(asset.tex.data) & 31u);
                CHECK_EQ(0u, reinterpret_cast<u32>(asset.plt.data) & 31u);
            }
        }
        extra::Tex0Info tv;
        if (extra::parseTex0(brres, sz, tv))
        {
            CHECK(tv.width > 0u && tv.height > 0u);
            CHECK_EQ(0u, reinterpret_cast<u32>(tv.data) & 31u);
        }
        extra::Plt0Info pv;
        if (extra::parsePlt0(brres, sz, pv))
        {
            CHECK(pv.entryCount > 0u);
            CHECK_EQ(0u, reinterpret_cast<u32>(pv.data) & 31u);
        }
    }

    // 3b. BRRES ResDic negative offsets (both strRel & dataRel), INT32_MIN UB guard, and EOF string bound (S5).
    {
        static u8 negBrres[0x160];
        memset(negBrres, 0, sizeof(negBrres));
        putBe32(negBrres + 0x00, 0x62726573u); // "bres"
        putBe16(negBrres + 0x04, 0xFEFFu);
        putBe32(negBrres + 0x08, sizeof(negBrres));
        putBe16(negBrres + 0x0C, 0x0010u);
        putBe16(negBrres + 0x0E, 1u);
        putBe32(negBrres + 0x10, 0x726F6F74u); // "root"
        putBe32(negBrres + 0x14, sizeof(negBrres) - 0x10u);
        // Root ResDic at 0x18 (1 entry -> 0x28 bytes)
        putBe32(negBrres + 0x18, 0x28u);
        putBe32(negBrres + 0x1C, 1u);
        putBe32(negBrres + 0x38, 0x48u); // strRel -> 0x60 ("3DModels(NW4R)")
        putBe32(negBrres + 0x3C, 0x88u); // dataRel -> 0xA0 (sub-ResDic)
        // Strings placed BEFORE sub-ResDic at 0xA0
        memcpy(negBrres + 0x60, "3DModels(NW4R)", 15);
        memcpy(negBrres + 0x70, "InfKumite0000_TopN", 19);
        memcpy(negBrres + 0x88, "InfKumite0001_TopN", 19);
        // Sub-ResDic at 0xA0 (5 entries -> 0x68 bytes -> ends at 0x108)
        putBe32(negBrres + 0xA0, 0x68u);
        putBe32(negBrres + 0xA4, 5u);
        // Entry 1: strRel = INT32_MIN, dataRel = INT32_MIN
        putBe32(negBrres + 0xB8 + 8u, 0x80000000u);
        putBe32(negBrres + 0xB8 + 12u, 0x80000000u);
        // Entry 2: negative strRel (-0x30 -> 0x70) and negative dataRel (-0x60 -> 0x40)
        putBe32(negBrres + 0xC8 + 8u, static_cast<u32>(-0x30));
        putBe32(negBrres + 0xC8 + 12u, static_cast<u32>(-0x60));
        // Entry 3: negative strRel (-0x18 -> 0x88) and negative dataRel (-0x50 -> 0x50)
        putBe32(negBrres + 0xD8 + 8u, static_cast<u32>(-0x18));
        putBe32(negBrres + 0xD8 + 12u, static_cast<u32>(-0x50));
        // Entry 4: valid name at 0x108 ("BadData") with dataRel = INT32_MIN
        memcpy(negBrres + 0x108, "BadData", 8);
        putBe32(negBrres + 0xE8 + 8u, 0x68u);
        putBe32(negBrres + 0xE8 + 12u, 0x80000000u);
        // Entry 5: unterminated string running to EOF (0x110..0x15F)
        memset(negBrres + 0x110, 'X', sizeof(negBrres) - 0x110u);
        putBe32(negBrres + 0xF8 + 8u, 0x70u);
        putBe32(negBrres + 0xF8 + 12u, 0x10u);

        extra::BrresView nv;
        REQUIRE(extra::brresOpen(negBrres, sizeof(negBrres), nv));
        extra::BrresEntry e0;
        extra::BrresEntry e1;
        CHECK(extra::brresFindInGroup(nv, "3DModels(NW4R)", "InfKumite0000_TopN", e0));
        CHECK(extra::brresFindInGroup(nv, "3DModels(NW4R)", "InfKumite0001_TopN", e1));
        CHECK_EQ(negBrres + 0x40, e0.data);
        CHECK_EQ(negBrres + 0x50, e1.data);
        extra::BrresEntry bad;
        CHECK(!extra::brresFindInGroup(nv, "3DModels(NW4R)", "BadData", bad));
        CHECK(!extra::brresFindInGroup(nv, "3DModels(NW4R)", "XXXXX", bad));
    }

    // 4. ARC entry-1 u32 wraparound + streaming LZ77 chunk equivalence & OOB guard (B8).
    static u8 arcHdr[256];
    for (int trial = 0; trial < 200; trial++)
    {
        u32 hdrLen = rng.u32Range(0u, sizeof(arcHdr));
        rng.fillBytes(arcHdr, hdrLen);
        if (hdrLen >= 0xA0u && rng.coin(70u))
        {
            putBe32(arcHdr + 0x00, 0x41524300u);
            putBe16(arcHdr + 0x06, static_cast<u16>(rng.u32Range(0u, 4u)));
            static const u32 kWrapSizes[] = {0u, 1u, 31u, 32u, 0xFFFFFFDFu, 0xFFFFFFE0u, 0xFFFFFFFFu};
            u32 sz0 = rng.coin(60u) ? kWrapSizes[rng.next() % 7u] : rng.next();
            putBe32(arcHdr + 0x44, sz0);
        }
        u32 streamOff = 0u, compSz = 0u;
        if (extra::rushParseOuterArcEntry1(arcHdr, hdrLen, streamOff, compSz))
        {
            CHECK(streamOff >= 0x80u);
            CHECK(streamOff <= hdrLen);
            CHECK(compSz >= 16u);
        }
    }

    // Streaming LZ77: arbitrary chunk splits produce identical TEX0 mip1 output to single-shot feed.
    static const u32 kRawTexSize = 64u + extra::kRushTexMip0Bytes + extra::kRushTexMip1Bytes;
    static u8 rawTex[64u + extra::kRushTexMip0Bytes + extra::kRushTexMip1Bytes];
    static u8 compTex[64u + extra::kRushTexMip0Bytes + extra::kRushTexMip1Bytes + 8192u];
    static u8 ring1[extra::kRushLzRingSize];
    static u8 ring2[extra::kRushLzRingSize];
    static u8 outSingle[extra::kRushTexMip1Bytes];
    static u8 outChunked[extra::kRushTexMip1Bytes];
    for (int trial = 0; trial < 8; trial++)
    {
        memset(rawTex, 0, sizeof(rawTex));
        putBe32(rawTex + 0, 0x54455830u); // "TEX0"
        putBe32(rawTex + 4, kRawTexSize);
        putBe32(rawTex + 16, 64u); // ofsData
        putBe16(rawTex + 28, extra::kRushTexSrcWidth);
        putBe16(rawTex + 30, extra::kRushTexSrcHeight);
        putBe32(rawTex + 32, extra::kRushTexFmtCmpr);
        // Fill mip1 payload with pseudo-random pattern with repeats.
        u8* mip1 = rawTex + 64u + extra::kRushTexMip0Bytes;
        for (u32 i = 0; i < extra::kRushTexMip1Bytes; i++)
        {
            mip1[i] = static_cast<u8>((i < 16u || rng.coin(30u)) ? (rng.next() & 0xFFu) : mip1[i - rng.u32Range(1u, 15u)]);
        }
        u32 compLen = compressLz77(rawTex, kRawTexSize, compTex, sizeof(compTex));
        REQUIRE(compLen > 4u);

        extra::RushTexStream s1;
        extra::rushTexStreamInit(s1, ring1, outSingle);
        memset(outSingle, 0xAA, sizeof(outSingle));
        extra::rushTexStreamFeed(s1, compTex, compLen);
        CHECK_EQ(1, static_cast<int>(s1.done));
        CHECK_EQ(0, static_cast<int>(s1.failed));
        CHECK_EQ(0, memcmp(outSingle, mip1, extra::kRushTexMip1Bytes));

        extra::RushTexStream s2;
        extra::rushTexStreamInit(s2, ring2, outChunked);
        memset(outChunked, 0x55, sizeof(outChunked));
        u32 pos = 0u;
        while (pos < compLen && !s2.done && !s2.failed)
        {
            u32 chunk = rng.u32Range(1u, 513u);
            if (chunk > compLen - pos)
            {
                chunk = compLen - pos;
            }
            extra::rushTexStreamFeed(s2, compTex + pos, chunk);
            pos += chunk;
        }
        CHECK_EQ(1, static_cast<int>(s2.done));
        CHECK_EQ(0, static_cast<int>(s2.failed));
        CHECK_EQ(0, memcmp(outChunked, mip1, extra::kRushTexMip1Bytes));
    }

    // Invalid LZ77 back-ref (disp > outPos) MUST fail cleanly without OOB writes.
    u8 badLz[] = {0x10u, 0x00u, 0x90u, 0x00u, 0x80u, 0x00u, 0x05u};
    extra::RushTexStream sb;
    extra::rushTexStreamInit(sb, ring1, outSingle);
    extra::rushTexStreamFeed(sb, badLz, sizeof(badLz));
    CHECK_EQ(1, static_cast<int>(sb.failed));

    // 5. Adversarial .tmr recording file handoff import (B5: misaligned placements / invalid areas).
    static u8 tmr[1024];
    for (int trial = 0; trial < 80; trial++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        host::card::reset();
        drainAllDrivers();

        u32 sz = rng.u32Range(sizeof(storage::FileHeader), sizeof(tmr));
        rng.fillBytes(tmr, sz);
        storage::FileHeader* fh = reinterpret_cast<storage::FileHeader*>(tmr);
        fh->magic = storage::kRecordingMagic;
        fh->format = storage::kRecordingFormat;
        fh->headerSize = sizeof(storage::FileHeader);
        fh->size = sz;
        fh->sequence = 0u;
        if (sz >= storage::kRecordingHeadBytes)
        {
            storage::RecordingHead* rh =
                reinterpret_cast<storage::RecordingHead*>(tmr + storage::kRecordingListBytes);
            if (rng.coin(50u))
            {
                rh->placements = rng.u32Range(0u, sz) | static_cast<u32>(rng.u32Range(1u, 3u));
            }
            else
            {
                rh->placements = rng.u32Range(0u, storage::kRecordingHeadBytes);
            }
        }
        resealBuf(tmr, sz);
        host::card::put("fuzz.tmr", tmr, sz);

        storage::detach();
        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        main::loadSettings(block);
        storage::Handoff* ho = storage::blockHandoff(block);
        ho->magic = storage::kHandoffMagic;
        ho->size = sz;
        strcpy(ho->name, "fuzz.tmr");
        storage::attach(block);
        tickMatch(6);
        storage::detach();
        CHECK_EQ(0, host::fakes::heapBlocks(Heaps::Network));
    }

    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
}

// B9, B10: Per-character bests monotonicity & SD v2 round-trip, RLE recording Slot
// bit-for-bit fidelity / edit / dropFront, and Alter Inputs frame bounds >= 255.
TEST(prop_storage, per_char_bests_and_rle_slots_alter_inputs)
{
    Rng rng(0xBE575005u);

    CHECK_EQ(drills::canonicalBestFighter(0x10), drills::canonicalBestFighter(0x12));
    for (int trial = 0; trial < 25; trial++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        host::card::reset();
        drainAllDrivers();

        u8* block = host::fakes::block();
        memset(block, 0, iface::kSettingsBlockSize);
        drills::Session* sess = menu::attachSession(block);
        REQUIRE(sess != NULL);

        u16 modelPerChar[drills::kBestSlots][drills::kPerCharBestFighters];
        u16 modelOverall[drills::kBestSlots];
        memset(modelPerChar, 0, sizeof(modelPerChar));
        memset(modelOverall, 0, sizeof(modelOverall));

        for (int op = 0; op < 60; op++)
        {
            int slot = rng.intRange(1, drills::kBestSlotUsedCount - 1);
            int gm = rng.coin(15u) ? 0x12 : rng.intRange(-2, 58);
            u16 cand = static_cast<u16>(rng.u32Range(0u, 65535u));

            u16 before = drills::getPerCharBest(sess, slot, gm);
            u16 beforeOverall = drills::getOverallBest(sess, slot);
            drills::recordPerCharBest(sess, slot, gm, cand);
            u16 after = drills::getPerCharBest(sess, slot, gm);
            u16 afterOverall = drills::getOverallBest(sess, slot);

            CHECK(after >= before);
            CHECK(afterOverall >= beforeOverall);
            CHECK(afterOverall >= after);

            if (cand > modelOverall[slot])
            {
                modelOverall[slot] = cand;
            }
            int cf = drills::canonicalBestFighter(gm);
            if (cf >= 0 && cf < drills::kPerCharBestFighters && cand > modelPerChar[slot][cf])
            {
                modelPerChar[slot][cf] = cand;
            }
        }

        menu::attachSession(block);
        for (int i = 0; i < 4; i++)
        {
            menu::bests::update();
        }
        menu::bests::detach();

        memset(block, 0, iface::kSettingsBlockSize);
        drills::Session* reloaded = menu::attachSession(block);
        REQUIRE(reloaded != NULL);
        for (int sl = 1; sl < drills::kBestSlotUsedCount; sl++)
        {
            for (int f = 0; f < drills::kPerCharBestFighters; f++)
            {
                int cf = drills::canonicalBestFighter(f);
                u16 got = drills::getPerCharBest(reloaded, sl, f);
                CHECK_EQ(static_cast<int>(modelPerChar[sl][cf]), static_cast<int>(got));
            }
            CHECK_EQ(static_cast<int>(modelOverall[sl]), static_cast<int>(drills::getOverallBest(reloaded, sl)));
        }

        drills::resetAllBests(reloaded);
        for (int sl = 1; sl < drills::kBestSlotUsedCount; sl++)
        {
            CHECK_EQ(0, static_cast<int>(drills::getOverallBest(reloaded, sl)));
        }
        menu::bests::detach();
    }

    // RLE Recording Slots: bit-for-bit round-trip, isolated slotEdit, slotDropFront, slotCopy (B10).
    host::mem::clearArena();
    host::fakes::reset();
    record::storageFree();
    REQUIRE(record::storageAllocate());
    record::Slot* slot = record::slotAt(0, 0);
    record::Slot* copySlot = record::slotAt(1, 0);
    REQUIRE(slot != NULL && copySlot != NULL);

    static record::Input ref[300];
    for (int trial = 0; trial < 40; trial++)
    {
        record::slotClear(*slot);
        int start = rng.intRange(0, 40);
        int len = rng.intRange(5, 180);
        for (int i = 0; i < len; i++)
        {
            memset(&ref[i], 0, sizeof(record::Input));
            ref[i].buttons = static_cast<u16>(rng.next() & 0xFFFFu);
            ref[i].x = static_cast<float>(rng.intRange(-80, 80)) / 80.0f;
            ref[i].y = static_cast<float>(rng.intRange(-80, 80)) / 80.0f;
            ref[i].cx = static_cast<float>(rng.intRange(-4, 4)) / 4.0f;
            ref[i].cy = static_cast<float>(rng.intRange(-4, 4)) / 4.0f;
            ref[i].l = static_cast<float>(rng.intRange(0, 10)) / 10.0f;
            ref[i].r = static_cast<float>(rng.intRange(0, 10)) / 10.0f;
            record::slotWrite(*slot, start + i, ref[i]);
        }
        CHECK_EQ(0, static_cast<int>(slot->lossy));
        CHECK_EQ(start, slot->start);
        CHECK_EQ(start + len, slot->end);

        record::Input out;
        for (int i = 0; i < len; i++)
        {
            REQUIRE(record::slotRead(*slot, start + i, out));
            CHECK(sameInputBits(ref[i], out));
        }

        int editIdx = rng.intRange(0, len - 1);
        record::Input patched = ref[editIdx];
        patched.buttons ^= 0x0100u;
        patched.x = -patched.x;
        REQUIRE(record::slotEdit(*slot, start + editIdx, patched));
        ref[editIdx] = patched;
        for (int i = 0; i < len; i++)
        {
            REQUIRE(record::slotRead(*slot, start + i, out));
            CHECK(sameInputBits(ref[i], out));
        }

        record::slotCopy(*copySlot, *slot);
        CHECK_EQ(slot->start, copySlot->start);
        CHECK_EQ(slot->end, copySlot->end);
        for (int i = 0; i < len; i++)
        {
            REQUIRE(record::slotRead(*copySlot, start + i, out));
            CHECK(sameInputBits(ref[i], out));
        }

        int drop = rng.intRange(1, len - 1);
        record::slotDropFront(*slot, start + drop);
        CHECK_EQ(0, slot->start);
        CHECK_EQ(len - drop, slot->end);
        for (int i = 0; i < len - drop; i++)
        {
            REQUIRE(record::slotRead(*slot, i, out));
            CHECK(sameInputBits(ref[drop + i], out));
        }
    }
    record::storageFree();
    CHECK_EQ(0, host::fakes::heapBlocks(Heaps::FighterTechqniq));

    // Recording slots starting at frame >= 255 (B10: u8 min truncation regression).
    static const int kStartEdges[] = {0, 1, 254, 255, 256, 300, 1000, 3580};
    for (u32 si = 0; si < sizeof(kStartEdges) / sizeof(kStartEdges[0]); si++)
    {
        host::mem::clearArena();
        host::fakes::reset();
        record::storageFree();
        REQUIRE(record::storageAllocate());
        record::Slot* as = record::slotAt(0, 0);
        REQUIRE(as != NULL);
        int st = kStartEdges[si];
        record::Input sample;
        memset(&sample, 0, sizeof(sample));
        sample.buttons = 0x0100u;
        for (int f = st; f < st + 12; f++)
        {
            record::slotWrite(*as, f, sample);
        }
        CHECK_EQ(st, as->start);
        CHECK_EQ(st + 12, as->end);
        record::Input got;
        CHECK(!record::slotRead(*as, st - 1, got));
        CHECK(record::slotRead(*as, st, got));
        CHECK(record::slotRead(*as, st + 11, got));
        CHECK(!record::slotRead(*as, st + 12, got));
        record::storageFree();
    }

    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
}

// Counterexample regression for S1 & S2:
//  - S1: Quick Setup updating SD while resident storage::State holds old baseline
//        must mark State::force so reverting back to S0 in the next match writes to SD.
//  - S2: Post-reset Quick Setup edit while reset write is still in flight must NOT
//        be dropped when flushChanges() runs while s_phase != kIdle.
TEST(prop_storage, quick_setup_baseline_revert_and_post_reset_inflight_edit)
{
    using menu::quickSetup::Input;
    Input none;
    memset(&none, 0, sizeof(none));
    none.type = gfPadType::GCC;

    Input pressDown = none;
    pressDown.held = pressDown.pressed = game::kPadDDown;
    Input pressUp = none;
    pressUp.held = pressUp.pressed = game::kPadDUp;
    Input pressRight = none;
    pressRight.held = pressRight.pressed = game::kPadDRight;
    Input pressA = none;
    pressA.held = pressA.pressed = game::kPadA;
    Input pressB = none;
    pressB.held = pressB.pressed = game::kPadB;

    // ---- S1: Match 1 (S0: hitboxes=0) -> Quick Setup (S1: hitboxes=1) -> Match 2 revert to S0 ----
    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();

    u8* block = bootMatchFresh();
    main::settings().general.diDisplay = 1;
    main::settings().display.inputViewer = 0;
    storage::settingsMenuClosed();
    tickMatch(6);
    storage::detach();

    menu::quickSetup::attach();
    menu::quickSetup::open(0, gfPadType::GCC);
    for (int i = 0; i < 3; i++)
    {
        menu::quickSetup::step(0, pressDown);
        menu::quickSetup::step(0, none);
    }
    menu::quickSetup::step(0, pressRight);
    menu::quickSetup::step(0, none);
    menu::quickSetup::step(0, pressB);
    for (int i = 0; i < 6; i++) menu::quickSetup::update();
    menu::quickSetup::detach();

    main::loadSettings(block);
    storage::attach(block);
    CHECK_EQ(1, static_cast<int>(main::settings().display.inputViewer));

    main::settings().display.inputViewer = 0;
    storage::settingsMenuClosed();
    tickMatch(6);
    storage::detach();

    bootMatchFresh();
    CHECK_EQ(0, static_cast<int>(main::settings().display.inputViewer));
    CHECK_EQ(1, static_cast<int>(main::settings().general.diDisplay));
    storage::detach();

    // ---- S2: Quick Setup Reset Lab Settings (in-flight async write) -> immediate Input Viewer edit -> detach ----
    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();

    block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    host::card::setDelay(3);
    menu::quickSetup::attach();
    menu::quickSetup::open(0, gfPadType::GCC);
    for (int i = 0; i < 7; i++)
    {
        menu::quickSetup::step(0, pressDown);
        menu::quickSetup::step(0, none);
    }
    menu::quickSetup::step(0, pressA);
    menu::quickSetup::step(0, none);
    menu::quickSetup::step(0, pressA);
    menu::quickSetup::step(0, none);
    menu::quickSetup::step(0, pressA);
    menu::quickSetup::step(0, none);
    menu::quickSetup::step(0, pressB);
    menu::quickSetup::step(0, none);
    for (int i = 0; i < 4; i++)
    {
        menu::quickSetup::step(0, pressUp);
        menu::quickSetup::step(0, none);
    }
    menu::quickSetup::step(0, pressRight);
    menu::quickSetup::step(0, none);
    menu::quickSetup::step(0, pressB);
    menu::quickSetup::detach();

    host::card::setDelay(0);
    bootMatchFresh();
    CHECK_EQ(1, static_cast<int>(main::settings().display.inputViewer));
    storage::detach();

    // ---- S3: Incomplete PerCharBests load (OOM on initial load) must never overwrite v2 card ----
    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();

    block = host::fakes::block();
    memset(block, 0, iface::kSettingsBlockSize);
    drills::Session* sess = menu::attachSession(block);
    REQUIRE(sess != NULL);
    drills::recordPerCharBest(sess, 1, 7, 42);
    menu::attachSession(block);
    for (int i = 0; i < 4; i++) menu::bests::update();
    menu::bests::detach();
    REQUIRE(host::card::has(kBestsA));
    u32 savedSz = host::card::size(kBestsA);
    static u8 savedCard[4096];
    REQUIRE(savedSz <= sizeof(savedCard));
    memcpy(savedCard, host::card::data(kBestsA), savedSz);

    // Simulate a session where v2 load hit OOM (perCharLoadIncomplete == 1, empty table, non-zero perCharCardSum).
    sess->perCharLoadIncomplete = 1u;
    drills::PerCharBests* t = drills::perCharBestsOf(sess);
    REQUIRE(t != NULL);
    memset(t->val, 0, sizeof(t->val));
    int writesBefore = host::card::writes();
    menu::bests::save(*sess);
    for (int i = 0; i < 4; i++) menu::bests::update();
    CHECK_EQ(writesBefore, host::card::writes());
    CHECK_EQ(0, memcmp(host::card::data(kBestsA), savedCard, savedSz));
    menu::bests::detach();

    host::mem::clearArena();
    host::fakes::reset();
    host::card::reset();
    drainAllDrivers();
}
