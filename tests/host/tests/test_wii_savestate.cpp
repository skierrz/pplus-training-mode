// In-match Wii controller savestate D-pad support (src/main/savestate/savestate.cpp):
// - Classic & Nunchuk bare D-pad Right (12f) saves, D-pad Left loads, D-pad hidden,
//   and side taunt appeal bits stripped in onFighterInput
// - Sideways Wii Remote bare D-pad Left/Right never saves, loads, or hides D-pad
// - Sideways Wii Remote - + D-pad Right/Left saves/loads, hides D-pad (never '-'),
//   and strips appeal bits in onFighterInput
// - Frame Advance with '-' bound gates out Sideways - + D-pad.
#define TM_MODULE_MAIN 1

#include <OS/OSTime.h>
#include <cstdio>
#include <ft/ft_entry.h>
#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <gf/gf_file_io_manager.h>
#include <gf/gf_pad_status.h>
#include <gm/gm_global.h>
#include <if/if_mngr.h>
#include <ip/ip_padconfig.h>
#include <so/effect/so_effect_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>
#include <types.h>

#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "main/cpu/driver.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/status_ids.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/savestate/settings.h"
#include "main/savestate/snapshot.h"
#include "main/savestate/trace.h"
#include "main/settings.h"
#include "main/ui/menu.h"
#include "main/ui/osd.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_map.h"
#include "shared/interface.h"
#include "shared/log.h"

namespace {
    struct SsStubs {
        int captures;
        int restores;
        int lastCapturedSlot;
        int lastRestoredSlot;
        int sdExports;
        int sdImports;
        char lastSdFile[24];
        tm::savestate::TmsResult sdResult;
        bool buffersHeld;
        u32 bankBytes;
        u32 baseBytes;
        u32 maxObservedBytes;
        u8 droppedMask;
        tm::savestate::SlotInfo info[tm::savestate::kSlotCount];
        bool ownerValid;
        tm::cpu::Owner owner;
    };
    static SsStubs s_ss;

    static void resetSsStubs()
    {
        memset(&s_ss, 0, sizeof(s_ss));
        s_ss.lastCapturedSlot = -1;
        s_ss.lastRestoredSlot = -1;
        s_ss.bankBytes = 12u * 1024u * 1024u;
        s_ss.baseBytes = 829792u;
    }
}

namespace {
    static int s_driverResets = 0;
    static int s_optionsResets = 0;
    static u8 s_quickMarksCleared = 0u;
}
namespace tm {
namespace lab {
    bool savestateBusy() { return false; }
    void savestateCopying() {}
    void savestateLoaded() {}
}
namespace cpu {
    void driverSaved(int) {}
    void driverLoaded(int) {}
    void driverResetSaved(int) { s_driverResets++; }
    void optionsSaved(int) {}
    void optionsLoaded(int) {}
    void optionsResetSaved(int) { s_optionsResets++; }
}
namespace record {
    void invalidateQuickMark(int slot)
    {
        if (slot >= 0 && slot < 8)
        {
            s_quickMarksCleared |= static_cast<u8>(1u << slot);
        }
    }
}
namespace savestate {
    Probe g_probe;
    void traceTop(char) {}
    bool parkTop() { return false; }
    void probeReset() { memset(&g_probe, 0, sizeof(g_probe)); }
    void heldPads(gfPadStatus*) {}
    bool layoutKnown() { return true; }
    Result capture(int which, u32 loopPass, bool allowEvict)
    {
        (void)allowEvict;
        s_ss.captures++;
        s_ss.lastCapturedSlot = which;
        s_ss.buffersHeld = true;
        if (which >= 0 && which < kSlotCount)
        {
            s_ss.info[which].valid = true;
            s_ss.info[which].loopPass = loopPass;
        }
        return kOk;
    }
    Result restore(int which, void (*)())
    {
        s_ss.restores++;
        s_ss.lastRestoredSlot = which;
        return kOk;
    }
    void invalidate(int which)
    {
        if (which >= 0 && which < kSlotCount)
        {
            s_ss.info[which].valid = false;
        }
    }
    bool droppedOther() { return s_ss.droppedMask != 0u; }
    u8 droppedQuickMask() { return s_ss.droppedMask; }
    void release(bool)
    {
        s_ss.buffersHeld = false;
        for (int i = 0; i < kSlotCount; i++)
        {
            s_ss.info[i].valid = false;
        }
    }
    bool holdingBuffers() { return s_ss.buffersHeld; }
    bool holdingFighter3Chunks() { return s_ss.buffersHeld; }
    const SlotInfo& slotInfo(int which)
    {
        return (which >= 0 && which < kSlotCount) ? s_ss.info[which] : s_ss.info[0];
    }
    u32 bankCapacityBytes() { return s_ss.buffersHeld ? s_ss.bankBytes : 0u; }
    u32 probeEligibleBankBytes() { return s_ss.bankBytes; }
    u32 dataBaselineBytes() { return s_ss.baseBytes; }
    u32 maxObservedSlotBytes() { return s_ss.maxObservedBytes; }
    const char* resultText(Result) { return "ok"; }
    void forgetStall() {}
    u32 usageHash() { return 0; }
    u32 fighterHeapHash() { return 0; }
    TmsResult exportSlotToSd(int which, const char* fileName)
    {
        s_ss.sdExports++;
        if (fileName != NULL)
        {
            strncpy(s_ss.lastSdFile, fileName, sizeof(s_ss.lastSdFile) - 1);
            s_ss.lastSdFile[sizeof(s_ss.lastSdFile) - 1] = '\0';
        }
        return (which >= 0 && which < kSlotCount && s_ss.info[which].valid) ? s_ss.sdResult : kTmsErrInvalidArg;
    }
    TmsResult importSlotFromSd(int which, const char* fileName, u32 loopPass)
    {
        s_ss.sdImports++;
        if (fileName != NULL)
        {
            strncpy(s_ss.lastSdFile, fileName, sizeof(s_ss.lastSdFile) - 1);
            s_ss.lastSdFile[sizeof(s_ss.lastSdFile) - 1] = '\0';
        }
        if (s_ss.sdResult == kTmsOk && which >= 0 && which < kSlotCount)
        {
            s_ss.buffersHeld = true;
            s_ss.info[which].valid = true;
            s_ss.info[which].loopPass = loopPass;
        }
        return s_ss.sdResult;
    }
}
}

// Keep savestate::* snapshot/trace symbols from above while renaming savestate.cpp's
// public entry points via savestate_uut.
namespace tm {
namespace savestate_uut {
    using savestate::kMaxQuickSlots;
    using savestate::kSlotQuick;
    using savestate::kSlotRecording;
    using savestate::kSlotCount;
    using savestate::kOk;
    using savestate::kErrNoRoom;
    using savestate::kErrTooBig;
    using savestate::kErrMatch;
    using savestate::kErrLayout;
    using savestate::kErrResources;
    using savestate::kErrChecksum;
    using savestate::kLeftLoadState;
    using savestate::kRightSaveState;
    using savestate::kMaxRandomPercent;
    using savestate::Result;
    using savestate::SlotInfo;
    using savestate::g_probe;
    using savestate::traceTop;
    using savestate::parkTop;
    using savestate::probeReset;
    using savestate::heldPads;
    using savestate::layoutKnown;
    using savestate::capture;
    using savestate::restore;
    using savestate::invalidate;
    using savestate::droppedOther;
    using savestate::droppedQuickMask;
    using savestate::release;
    using savestate::holdingBuffers;
    using savestate::holdingFighter3Chunks;
    using savestate::slotInfo;
    using savestate::bankCapacityBytes;
    using savestate::probeEligibleBankBytes;
    using savestate::dataBaselineBytes;
    using savestate::maxObservedSlotBytes;
    using savestate::computeSlotCount;
    using savestate::resultText;
    using savestate::forgetStall;
    using savestate::TmsResult;
    using savestate::kTmsOk;
    using savestate::kTmsErrInvalidArg;
    using savestate::kTmsErrIoOpen;
    using savestate::kTmsErrIoRead;
    using savestate::kTmsErrIoWrite;
    using savestate::kTmsErrMismatchSetup;
    using savestate::kTmsErrMismatchLayout;
    using savestate::kTmsErrMismatchArchives;
    using savestate::kTmsErrMismatchSndArcs;
    using savestate::kTmsErrMismatchCodeset;
    using savestate::kTmsErrTooBig;
    using savestate::kTmsErrBadMagic;
    using savestate::kTmsErrBadVersion;
    using savestate::kTmsErrBadHeaderSize;
    using savestate::kTmsErrBadHeaderCrc;
    using savestate::kTmsErrBadPayloadCrc;
    using savestate::TmsOpArgs;
    using savestate::exportSlotToSd;
    using savestate::importSlotFromSd;
}
}

#define savestate savestate_uut
#include "main/savestate/savestate.cpp"
#undef savestate

using namespace tm;

namespace {
    void setupSavestateWorld()
    {
        resetSsStubs();
        main::loadSettings(host::fakes::block());
        main::resetSettings();
        host::fakes::match().running = true;
        host::fakes::match().training = true;
        host::fakes::match().paused = false;
        // Two fighters + trainingCpus == 1 + empty IO queues so blocked() returns NULL.
        g_ftEntryManager = host::mem::make<ftEntryManager>();
        g_ftEntryManager->reset();
        g_ftManager = host::mem::make<ftManager>();
        for (int p = 0; p < 2; p++)
        {
            host::fakes::FakeFighter& ff = host::fakes::addFighter();
            ftEntry* e = host::mem::make<ftEntry>();
            e->m_entryId = p;
            e->m_playerNo = p;
            e->m_activeInstanceIndex = 0;
            e->m_instances[0].m_fighter = ff.fighter;
            e->m_owner = host::mem::make<ftOwner>();
            g_ftEntryManager->setSlot(p, e);
            host::fakes::setPlayer(p, static_cast<u8>(p == 0 ? 0 : 7), static_cast<u8>(p), 0, 0);
        }
        // ftManager::getEntryCount() reads m_entryCount; set via placement on g_ftManager if present,
        // else check ft_manager.h. Also set IfMngr -> IfMinigameTraining (+0x20 = 1 CPU).
        g_IfMngr = host::mem::make<IfMngr>();
        u8* trMenu = static_cast<u8*>(host::mem::alloc(0x40, 8));
        *reinterpret_cast<u32*>(trMenu + 0x20) = 1;
        *reinterpret_cast<u32*>(g_IfMngr->raw + 0x78) = reinterpret_cast<u32>(trMenu);
        // Empty file IO queues (+0x8 and +0xC -> queue -> +0x18 ring -> +0x2 count == 0).
        for (int q = 0; q < 2; q++)
        {
            u8* queue = static_cast<u8*>(host::mem::alloc(0x20, 8));
            u8* ring = static_cast<u8*>(host::mem::alloc(0x10, 8));
            *reinterpret_cast<u32*>(queue + 0x18) = reinterpret_cast<u32>(ring);
            *reinterpret_cast<u32*>(g_gfFileIOManager->raw + 0x8 + q * 4) = reinterpret_cast<u32>(queue);
        }
        savestate_uut::attach();
        savestate_uut::s_autoDone = true; // skip match-start autoSave in unit tests
    }

    void initSsPads(gfPadStatus pads[iface::kPadCount], u32 mask, u32 wiiType)
    {
        memset(pads, 0, sizeof(gfPadStatus) * iface::kPadCount);
        for (int i = 0; i < iface::kPadCount; i++)
        {
            bool on = (mask & (1u << i)) != 0;
            pads[i].m_error = static_cast<s8>(on ? gfPadError::NONE : gfPadError::NO_CONTROLLER);
            pads[i].m_controllerType = static_cast<gfPadType::PadType>(i < 4 ? gfPadType::GCC : wiiType);
        }
    }

    void setSsPad(gfPadStatus& p, u32 bits)
    {
        p.m_buttonsCurrentFrame.bits = bits;
        p.m_buttonsCurrentFrame2.bits = bits;
        p.m_buttonsHeld.bits = bits;
        p.m_buttonsPressedThisFrame.bits = bits;
        p.m_buttonsPressedThisFrame2.bits = bits;
    }
}

TEST(wii_savestate, classic_and_nunchuk_dpad_save_load_and_hide)
{
    setupSavestateWorld();
    gfPadStatus pads[iface::kPadCount];
    initSsPads(pads, 1u << 4, gfPadType::WII_CLASSIC);
    host::fakes::setPlayerPort(0, 4);

    // Neutral pass to register Classic port 5.
    savestate_uut::onPads(iface::kPadsSystem, pads);
    savestate_uut::onPads(iface::kPadsGame, pads);

    // Hold D-pad Right 12 passes on Classic -> saves and hides D-pad Right!
    for (int f = 0; f < 12; f++)
    {
        setSsPad(pads[4], game::kPadDRight);
        savestate_uut::onPads(iface::kPadsSystem, pads);
        CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
        setSsPad(pads[4], game::kPadDRight);
        savestate_uut::onPads(iface::kPadsGame, pads);
        CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    }
    CHECK_EQ(1, s_ss.captures);

    // Wait out 24-frame lockout, then Nunchuk D-pad Left loads!
    pads[4].m_controllerType = gfPadType::NUNCHUK;
    for (int f = 0; f < 26; f++)
    {
        setSsPad(pads[4], 0);
        savestate_uut::onPads(iface::kPadsSystem, pads);
    }
    setSsPad(pads[4], game::kPadDLeft);
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(1, s_ss.restores);
    CHECK_EQ(0u, pads[4].m_buttonsCurrentFrame.bits);
    savestate_uut::detach();
}

TEST(wii_savestate, sideways_bare_dpad_untouched_minus_chord_saves_and_loads)
{
    setupSavestateWorld();
    gfPadStatus pads[iface::kPadCount];
    initSsPads(pads, 1u << 4, gfPadType::WIIMOTE);
    host::fakes::setPlayerPort(0, 4);
    savestate_uut::onPads(iface::kPadsSystem, pads);

    // Bare D-pad Right held 14 passes on Sideways Wii Remote: MUST NOT save or hide!
    for (int f = 0; f < 14; f++)
    {
        setSsPad(pads[4], game::kPadDRight);
        savestate_uut::onPads(iface::kPadsSystem, pads);
        CHECK_EQ(static_cast<u32>(game::kPadDRight), pads[4].m_buttonsCurrentFrame.bits);
        savestate_uut::onPads(iface::kPadsGame, pads);
        CHECK_EQ(static_cast<u32>(game::kPadDRight), pads[4].m_buttonsCurrentFrame.bits);
    }
    CHECK_EQ(0, s_ss.captures);

    // - + D-pad Right held 12 passes: saves, hides D-pad Right, NEVER hides '-' itself!
    setSsPad(pads[4], 0);
    savestate_uut::onPads(iface::kPadsSystem, pads);
    for (int f = 0; f < 12; f++)
    {
        setSsPad(pads[4], game::kPadWiiMinus | game::kPadDRight);
        savestate_uut::onPads(iface::kPadsSystem, pads);
        CHECK_EQ(static_cast<u32>(game::kPadWiiMinus), pads[4].m_buttonsCurrentFrame.bits);
    }
    CHECK_EQ(1, s_ss.captures);

    // Wait out lockout, then bare D-pad Left must NOT load or hide.
    for (int f = 0; f < 26; f++)
    {
        setSsPad(pads[4], 0);
        savestate_uut::onPads(iface::kPadsSystem, pads);
    }
    setSsPad(pads[4], game::kPadDLeft);
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(0, s_ss.restores);
    CHECK_EQ(static_cast<u32>(game::kPadDLeft), pads[4].m_buttonsCurrentFrame.bits);

    // - + D-pad Left loads and hides D-pad Left (never '-' itself).
    setSsPad(pads[4], 0);
    savestate_uut::onPads(iface::kPadsSystem, pads);
    setSsPad(pads[4], game::kPadWiiMinus | game::kPadDLeft);
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(1, s_ss.restores);
    CHECK_EQ(static_cast<u32>(game::kPadWiiMinus), pads[4].m_buttonsCurrentFrame.bits);

    // Frame Advance active with '-' bound (advanceButton == L): - + D-pad Left is gated out!
    main::settings().general.frameAdvance = 1;
    main::settings().controls.advanceButton = main::kAdvanceL;
    setSsPad(pads[4], 0);
    savestate_uut::onPads(iface::kPadsSystem, pads);
    setSsPad(pads[4], game::kPadWiiMinus | game::kPadDLeft);
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(1, s_ss.restores);
    CHECK_EQ(static_cast<u32>(game::kPadWiiMinus | game::kPadDLeft), pads[4].m_buttonsCurrentFrame.bits);
    savestate_uut::detach();
}

TEST(wii_savestate, has_quick_state_ignores_autosave_tracks_manual_save_and_request_load)
{
    setupSavestateWorld();
    gfPadStatus pads[iface::kPadCount];
    initSsPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);

    // 1. Fresh attach: no quick state yet.
    CHECK(!savestate_uut::hasQuickState());

    // 2. Match-start auto-save captures kSlotQuick, but hasQuickState() stays false
    //    until the player explicitly saves a quick savestate.
    savestate_uut::s_autoDone = false;
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(1, s_ss.captures);
    CHECK(s_ss.info[savestate::kSlotQuick].valid);
    CHECK(!savestate_uut::hasQuickState());

    // 3. Holding D-pad Right 12 frames performs a manual save -> hasQuickState() becomes true!
    for (int f = 0; f < 12; f++)
    {
        setSsPad(pads[0], game::kPadDRight);
        savestate_uut::onPads(iface::kPadsSystem, pads);
    }
    CHECK_EQ(2, s_ss.captures);
    CHECK(savestate_uut::hasQuickState());

    // 4. Programmatic requestLoad() (used by Combo Lab Reset Target == Savestate) loads cleanly
    //    on the next system pad pass and keeps hasQuickState() true for subsequent resets.
    setSsPad(pads[0], 0);
    savestate_uut::requestLoad();
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(1, s_ss.restores);
    CHECK(savestate_uut::hasQuickState());
    // Following pass with no new request must NOT reload again.
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(1, s_ss.restores);

    // 5. Fighter swap clears buffers -> hasQuickState() returns false cleanly.
    savestate_uut::resetForSwap();
    CHECK(!savestate_uut::hasQuickState());
    savestate_uut::detach();
}

TEST(wii_savestate, multi_slot_selection_independence_and_dynamic_clamping)
{
    // Pure clamping formula across 1v1 normal (up to 8 slots with Tier-2 + delta), heavy, 3P, and 4P banks.
    CHECK_EQ(4, savestate::computeSlotCount(12580000u, 830000u, 2580000u));
    CHECK_EQ(5, savestate::computeSlotCount(13950000u, 830000u, 2500000u));
    CHECK_EQ(8, savestate::computeSlotCount(25000000u, 830000u, 2500000u));
    CHECK_EQ(3, savestate::computeSlotCount(12580000u, 830000u, 3300000u));
    CHECK_EQ(2, savestate::computeSlotCount(7000000u, 830000u, 2600000u));
    CHECK_EQ(0, savestate::computeSlotCount(1900000u, 0u, 0u));

    setupSavestateWorld();
    gfPadStatus pads[iface::kPadCount];
    initSsPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);

    // Default selection is slot 0; 12 MiB bank exposes all 4 quick slots.
    CHECK_EQ(0, savestate_uut::selectedSlot());
    CHECK_EQ(4, savestate_uut::slotCount());
    CHECK(!savestate_uut::selectSlot(-1));
    CHECK(!savestate_uut::selectSlot(4));
    CHECK_EQ(0, savestate_uut::selectedSlot());

    // Select slot 2, save, verify only slot 2 has manual state.
    CHECK(savestate_uut::selectSlot(2));
    CHECK_EQ(2, savestate_uut::selectedSlot());
    savestate_uut::requestSave();
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(2, s_ss.lastCapturedSlot);
    CHECK(savestate_uut::slotHasState(2));
    CHECK(savestate_uut::hasQuickState());
    CHECK(!savestate_uut::slotHasState(0));
    CHECK(!savestate_uut::slotHasState(1));

    // Switch to slot 1: empty, then save & load independently.
    CHECK(savestate_uut::selectSlot(1));
    CHECK(!savestate_uut::hasQuickState());
    savestate_uut::requestSave();
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(1, s_ss.lastCapturedSlot);
    CHECK(savestate_uut::slotHasState(1));
    CHECK(savestate_uut::slotHasState(2));

    savestate_uut::selectSlot(2);
    savestate_uut::requestLoad();
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK_EQ(2, s_ss.lastRestoredSlot);

    // Tighter observed bank clamps slotCount() cleanly and rejects OOB selectSlot.
    s_ss.bankBytes = 7000000u;
    s_ss.maxObservedBytes = 2700000u;
    CHECK_EQ(2, savestate_uut::slotCount());
    CHECK(!savestate_uut::selectSlot(2));
    CHECK(savestate_uut::selectSlot(0));

    // Fighter swap resets selected slot back to 0 and clears all quick slots.
    savestate_uut::selectSlot(1);
    savestate_uut::resetForSwap();
    CHECK_EQ(0, savestate_uut::selectedSlot());
    CHECK(!savestate_uut::slotHasState(1));
    CHECK(!savestate_uut::slotHasState(2));
    savestate_uut::detach();
}

TEST(wii_savestate, savestate_rng_policy_and_tms_sd_slot_io)
{
    // 1. Savestate RNG policy: Exact (0) never re-seeds; Fresh (1) re-seeds ONLY quick slots
    //    on non-direct loads, keeping Recordings (slot 8) and Replay Takeover (direct=true) deterministic.
    CHECK(!savestate_uut::shouldReseedRngOnLoad(0, false, main::kSavestateRngExact));
    CHECK(savestate_uut::shouldReseedRngOnLoad(0, false, main::kSavestateRngFresh));
    CHECK(savestate_uut::shouldReseedRngOnLoad(7, false, main::kSavestateRngFresh));
    CHECK(!savestate_uut::shouldReseedRngOnLoad(savestate::kSlotRecording, false, main::kSavestateRngFresh));
    CHECK(!savestate_uut::shouldReseedRngOnLoad(0, true, main::kSavestateRngFresh));

    // Fresh RNG mixer always produces a distinct non-zero seed for all three Brawl PRNG globals.
    const u32 prev = 0x12345678u;
    const u32 s0 = savestate_uut::mixFreshRngSeed(prev, 0x00ABCDEFu, 0xA5A5A5A5u);
    const u32 s1 = savestate_uut::mixFreshRngSeed(prev, 0x00ABCDEFu, 0x5A5A5A5Au);
    const u32 s2 = savestate_uut::mixFreshRngSeed(prev, 0x00ABCDEFu, 0x3C3C3C3Cu);
    CHECK(s0 != 0u && s0 != prev);
    CHECK(s1 != 0u && s1 != prev && s1 != s0);
    CHECK(s2 != 0u && s2 != prev && s2 != s0 && s2 != s1);
    CHECK(savestate_uut::mixFreshRngSeed(0u, 0u, 0u) != 0u);

    // 2. Persistent .tms SD save/load filenames, slot state updates, and plain-English error messages.
    setupSavestateWorld();
    struct LocalTmsHook {
        static u32 backend(u32 op, u32, const void* ptr)
        {
            if (ptr == NULL)
            {
                return static_cast<u32>(savestate::kTmsErrInvalidArg);
            }
            const savestate::TmsOpArgs* a = static_cast<const savestate::TmsOpArgs*>(ptr);
            if (op == 15u)
            {
                if (a->outMsg != NULL)
                {
                    *a->outMsg = (a->arg == static_cast<int>(savestate::kTmsErrMismatchSetup))
                                     ? "Different stage, fighters, or costumes"
                                     : "File not found or SD unavailable";
                }
                return static_cast<u32>(savestate::kTmsOk);
            }
            char name[16];
            snprintf(name, sizeof(name), "slot%d.tms", a->arg + 1);
            if (op == 13u)
            {
                return static_cast<u32>(savestate::exportSlotToSd(a->arg, name));
            }
            if (op == 14u)
            {
                return static_cast<u32>(savestate::importSlotFromSd(a->arg, name, a->loopPass));
            }
            return static_cast<u32>(savestate::kTmsErrInvalidArg);
        }
    };
    main::ExtraHooks fakeHooks;
    memset(&fakeHooks, 0, sizeof(fakeHooks));
    fakeHooks.abiMagic = main::kExtraHooksMagic;
    fakeHooks.abiVersion = main::kExtraHooksVersion;
    fakeHooks.abiSize = static_cast<u16>(sizeof(fakeHooks));
    fakeHooks.backendHook = LocalTmsHook::backend;
    main::setExtraHooks(&fakeHooks);

    gfPadStatus pads[iface::kPadCount];
    initSsPads(pads, 1u << 0, gfPadType::GCC);
    host::fakes::setPlayerPort(0, 0);

    // Empty slot refuses saveSlotToSd cleanly without calling exportSlotToSd.
    CHECK_EQ(static_cast<int>(savestate::kTmsErrInvalidArg), static_cast<int>(savestate_uut::slotSdOp(2, false)));
    CHECK_EQ(0, s_ss.sdExports);

    // Save slot 2 into RAM, then export to slot3.tms.
    REQUIRE(savestate_uut::selectSlot(2));
    savestate_uut::requestSave();
    savestate_uut::onPads(iface::kPadsSystem, pads);
    CHECK(savestate_uut::slotReady(2));
    s_ss.sdResult = savestate::kTmsOk;
    CHECK_EQ(static_cast<int>(savestate::kTmsOk), static_cast<int>(savestate_uut::slotSdOp(2, false)));
    CHECK_EQ(1, s_ss.sdExports);
    CHECK_STR("slot3.tms", s_ss.lastSdFile);

    // Load slot4.tms into empty slot 3 (simulating eviction of slot 2):
    // marks slot 3 manual/valid, resets CPU/recording metadata, and syncs evicted victim!
    s_driverResets = 0;
    s_optionsResets = 0;
    s_quickMarksCleared = 0u;
    s_ss.droppedMask = static_cast<u8>(1u << 2);
    CHECK(!savestate_uut::slotReady(3));
    CHECK_EQ(static_cast<int>(savestate::kTmsOk), static_cast<int>(savestate_uut::slotSdOp(3, true)));
    CHECK_EQ(1, s_ss.sdImports);
    CHECK_STR("slot4.tms", s_ss.lastSdFile);
    CHECK(savestate_uut::slotReady(3));
    CHECK(savestate_uut::slotHasState(3));
    CHECK(!savestate_uut::slotHasState(2)); // evicted victim cleared!
    CHECK_EQ(1, s_driverResets);
    CHECK_EQ(1, s_optionsResets);
    CHECK_EQ(static_cast<unsigned>((1u << 2) | (1u << 3)), static_cast<unsigned>(s_quickMarksCleared));
    CHECK_EQ(3, savestate_uut::selectedSlot());
    s_ss.droppedMask = 0u;

    // Mode-blocked sessions refuse slotCount() and slotSdOp().
    savestate_uut::setModeBlocked(true);
    CHECK_EQ(0, savestate_uut::slotCount());
    CHECK_EQ(static_cast<int>(savestate::kTmsErrInvalidArg), static_cast<int>(savestate_uut::slotSdOp(3, true)));
    savestate_uut::setModeBlocked(false);

    // Error messages stay concise and honest for every major TmsResult.
    CHECK(strcmp(savestate_uut::tmsResultMessage(savestate::kTmsErrMismatchSetup),
                 "Different stage, fighters, or costumes") == 0);
    CHECK(strcmp(savestate_uut::tmsResultMessage(savestate::kTmsErrIoOpen),
                 "File not found or SD unavailable") == 0);
    main::setExtraHooks(NULL);
    savestate_uut::detach();
}

TEST(wii_savestate, loading_files_replay_parked_predicate)
{
    // RSBE01 0x800228C8 / 0x80023114: 0x20 = ioDone, 0x02 = syncWithReplay, 0x01 = replayApproved.
    CHECK(savestate_uut::isReplayParkedFileRequest(0x22u));
    CHECK(savestate_uut::isReplayParkedFileRequest(0xA2u)); // real observed byte on parked Assist/Pokemon preloads
    CHECK(!savestate_uut::isReplayParkedFileRequest(0x00u));
    CHECK(!savestate_uut::isReplayParkedFileRequest(0x02u)); // replay-synced but I/O not finished yet
    CHECK(!savestate_uut::isReplayParkedFileRequest(0x20u)); // non-replay-synced completed request
    CHECK(!savestate_uut::isReplayParkedFileRequest(0x23u)); // already approved and about to pop on main thread
}
