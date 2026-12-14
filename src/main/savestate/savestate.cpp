#include "main/savestate/savestate.h"

#include <OS/OSTime.h>
#include <cstdio>
#include <ft/ft_entry.h>
#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <gf/gf_file_io_manager.h>
#include <gf/gf_pad_status.h>
#include <gm/gm_global.h>
#include <if/if_mngr.h>
#ifdef __MWERKS__
#include <gm/gm_global_mode_melee.h>
#include <it/it_manager.h>
#endif
#include <memory.h>
#include <so/effect/so_effect_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/status/so_status_module_impl.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>
#include <types.h>

#include "extra/olimar_pikmin_logic.h"
#include "main/cpu/driver.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/pad_inmatch.h"
#include "main/game/replay_takeover.h"
#include "main/game/status_ids.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "shared/pplus_addrs.h"
#include "main/lab.h"
#include "main/record/record.h"
#include "main/savestate/settings.h"
#include "main/savestate/snapshot.h"
#include "main/savestate/trace.h"
#include "main/settings.h"
#include "main/ui/menu.h"
#include "main/ui/osd.h"
#include "main/ui/settings_modal.h"
#include "shared/game/code_probe.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/interface.h"
#include "shared/log.h"

// Savestates (savestate.h): saves and loads the match's memory between game
// steps. Preconditions, preserved state, and feedback: docs/internals.md,
// "Savestate preconditions", "Our own state across a savestate load", and
// "Savestate feedback".
namespace tm {
namespace savestate {
    using main::settings;

    enum {
        kPorts = iface::kPadCount, // 0-3 GameCube, 4-7 Wii
        kDpadLeft = 0x1,
        kDpadRight = 0x2,
        // Hold D-pad right 12 frames (0.2 s) to save; 24 frames (0.4 s) of
        // lockout after a save prevents accidental double saves or loads.
        kSaveHold = 12,
        kLockout = 24,
        kOsdId = osd::kIdSavestate,
        // g_IfMngr +0x78 -> IfMinigameTraining: +0x20 is No. of CPUs (1-3;
        // read in the emulator while stepping it in the pause menu: it
        // changes at once, the fighters are added after the pause closes).
        kIfTraining = 0x78,
        kTrainingCpus = 0x20,
        // g_gfFileIOManager: +0x8 and +0xC point at its two request queues,
        // whose +0x18 points at a ring {u16 capacity, u16 count, entries};
        // count is 0 whenever nothing is being loaded (sampled every two
        // frames from the stage select through a match start).
        kIoQueue1 = 0x8,
        kIoQueue2 = 0xC,
        kQueueRing = 0x18,
        kRingCount = 0x2,
        kRingItems = 0x4,
        kReqFlags17 = 0x17,
        // gfFileIORequest +0x17 bits verified in RSBE01 0x800228C8 & 0x80023114:
        //   0x20 (unk17_b5): background gfFileIOThread finished I/O
        //   0x02 (unk17_b1): replay-synced request held in m_queue2 until replay CRC
        //   0x01 (unk17_b0): replay CRC matched (ready to pop on next main-thread tick)
        kReqIoDoneBit = 0x20,
        kReqReplaySyncBit = 0x02,
        kReqReplayApprovedBit = 0x01,
        // soSoundModuleImpl's vtable slot 11 is stopStatusSE: it stops the
        // sound handle at +0x38 (read from its code on this build).
        kStopStatusSeSlot = 11
    };

    enum Request {
        kNone = 0,
        kSave = 1,
        kLoad = 2
    };

    // Feedback tiers: silent internal saves, menu/recording sound-only saves,
    // and D-pad saves with sound plus a subtle screen flash.
    enum Feedback {
        kQuiet = 0,
        kSounds = 1,
        kFlash = 2
    };

    // Brief cool-tinted fade drawn before our HUD/overlays so text stays crisp.
    static const u8 kFlashAlpha[] = {36, 26, 16, 8, 4};
    enum { kFlashFrames = sizeof(kFlashAlpha) / sizeof(kFlashAlpha[0]) };
    // The flash moves one frame per main-loop pass and starts on the pass
    // after the save: the saving pass's picture is never shown (measured
    // frame by frame: started on that pass, its second frame showed first).

    static bool s_known = false;
    static bool s_replaySession = false;
    static u32 s_loop = 0;
    static u32 s_heldRight = 0;
    static bool s_holdUsed = false; // this hold of D-pad right has saved
    static u32 s_prevHeld[kPorts];
    static u8 s_prevType[kPorts]; // 0xFF when disconnected
    static u32 s_lockout = 0;
    static int s_menuRequest = kNone;
    static int s_recRequest = kNone;
    static bool s_recFeedback = false;
    static bool s_recAllowEvict = true;
    static bool s_recSkipRandom = false;
    static int s_feedback = kQuiet; // of the save or load running now
    static Listener s_listener = NULL;
    static u32 s_saves = 0;
    static u32 s_loads = 0;
    static u32 s_refusals = 0;
    static u32 s_random = 1;
    // Match-start auto-save: retried until taken or permanently refused;
    // s_autoHeld while slot 0 holds it so it can be dropped silently.
    static bool s_autoDone = false;
    static bool s_autoHeld = false;
    static int s_selectedSlot = kSlotQuick;
    static bool s_slotManual[kMaxQuickSlots]; // true after an explicit quick save in that slot
    static bool s_modeBlocked = false;        // true while a curated mode disables quick savestates
    static u32 s_effectiveBound = 0;          // bound D-pad bits active on current live pass
    static bool s_flash = false;              // a save's flash is on
    static u32 s_flashLoop = 0;               // s_loop of the pass that saved

    static void clearManualFlags()
    {
        for (int i = 0; i < kMaxQuickSlots; i++)
        {
            s_slotManual[i] = false;
        }
    }

    static bool anyManualQuick()
    {
        for (int i = 0; i < kMaxQuickSlots; i++)
        {
            if (s_slotManual[i] && slotInfo(i).valid)
            {
                return true;
            }
        }
        return false;
    }

    // The human's HUD slot (the OSD stack a refusal goes to).
    static int humanSlot()
    {
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            if (game::humanPlayer(refs[i].playerNo))
            {
                return refs[i].playerNo;
            }
        }
        return n > 0 ? refs[0].playerNo : 0;
    }

    // A refusal the player could not otherwise tell the reason of, as an
    // OSD message in the human's stack (lines short enough for its box).
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void refusal(const char* text)
    {
        osd::post(humanSlot(), kOsdId, osd::kRed, "%s", text);
    }

    static void saveFailed(Result r)
    {
        refusal(r == kErrTooBig ? "Save failed:\nno room beside\nthe recording"
                                : (r == kErrNoRoom ? "Save failed:\nout of memory"
                                                   : "Save failed:\nmemory\nunreadable"));
    }

    // Nothing saved: plays the error sound alone without posting an OSD.
    static void loadFailed(Result r)
    {
        if (r == kErrMatch || r == kErrLayout || r == kErrResources || r == kErrChecksum)
        {
            refusal(r == kErrMatch       ? "Load failed:\nanother match"
                    : r == kErrLayout    ? "Load failed:\nmemory moved"
                    : r == kErrResources ? "Load failed:\nfiles changed\nsince the save"
                                         : "Load failed:\nstate overwritten");
        }
    }

    static void sound(int id)
    {
        ui::menuSound(id);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static void savedFeedback()
    {
        if (s_feedback == kQuiet)
        {
            return;
        }
        sound(game::kSoundConfirm);
        if (s_feedback == kFlash && !settings().general.frameAdvance)
        {
            s_flash = true;
            s_flashLoop = s_loop;
        }
    }

    static u32 nextRandom()
    {
        s_random = s_random * 1103515245u + 12345u;
        return s_random >> 8;
    }

    static void reseedGameRng()
    {
#ifdef __MWERKS__
        static const u32 kAddrs[3] = {addrs::dol::kRngSeed, addrs::dol::kRngOtherSeed, addrs::dol::kLibcRandSeed};
        static const u32 kSalts[3] = {0xA5A5A5A5u, 0x5A5A5A5Au, 0x3C3C3C3Cu};
        u32 ent = nextRandom() ^ OSGetTick();
        for (int i = 0; i < 3; i++)
        {
            u32* p = reinterpret_cast<u32*>(kAddrs[i]);
            *p = mixFreshRngSeed(*p, ent, kSalts[i]);
        }
#endif
    }

    // ---- preconditions --------------------------------------------------

    static int trainingCpus()
    {
        IfMngr* manager = g_IfMngr;
        if (!game::isRam(manager))
        {
            return -1;
        }
        const void* menu = reinterpret_cast<const void*>(game::wordAt(manager, kIfTraining));
        return game::isRam(menu) ? static_cast<int>(game::wordAt(menu, kTrainingCpus)) : -1;
    }

    static bool queueBusy(u32 queue, bool skipReplayParked)
    {
        if (!game::isRam(reinterpret_cast<void*>(queue)))
        {
            return true;
        }
        u32 ring = game::wordAt(reinterpret_cast<void*>(queue), kQueueRing);
        if (!game::isRam(reinterpret_cast<void*>(ring)))
        {
            return true;
        }
        u16 count = *reinterpret_cast<const u16*>(ring + kRingCount);
        if (count == 0u)
        {
            return false;
        }
        if (!skipReplayParked)
        {
            return true;
        }
        u16 cap = *reinterpret_cast<const u16*>(ring);
        if (count > cap || count > 128u)
        {
            return true;
        }
        for (u16 i = 0u; i < count; i++)
        {
            u32 req = game::wordAt(reinterpret_cast<void*>(ring), kRingItems + static_cast<u32>(i) * 4u);
            if (!game::isRam(reinterpret_cast<void*>(req)))
            {
                return true;
            }
            u8 flags17 = game::byteAt(reinterpret_cast<const void*>(req), kReqFlags17);
            if (!isReplayParkedFileRequest(flags17))
            {
                return true;
            }
        }
        return false;
    }

#pragma force_active on
    bool loadingFiles()
    {
        gfFileIOManager* io = g_gfFileIOManager;
        if (!game::isRam(io))
        {
            return true;
        }
        if (queueBusy(game::wordAt(io, kIoQueue1), false))
        {
            return true;
        }
        return queueBusy(game::wordAt(io, kIoQueue2), s_replaySession);
    }
#pragma force_active reset

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool transformed(const game::FighterRef& ref)
    {
        ftEntryManager* entries = g_ftEntryManager;
        ftEntry* entry = game::isRam(entries) ? entries->getEntity(ref.entryId) : NULL;
        if (!game::isRam(entry))
        {
            return true;
        }
        int active = entry->m_activeInstanceIndex;
        if (active < 0 || active >= 4)
        {
            return true;
        }
        int kind = static_cast<int>(entry->m_instances[active].m_kind);
        // Timed Final Smash forms (Giga Bowser 0x30, Wario-Man 0x31) remain
        // blocked when entered mid-match; steady-state CSS picks (active == 0)
        // and steady-state Zelda/Sheik or Samus/ZSS forms (active == 1) are allowed.
        if (active != 0 && (kind == 0x30 || kind == 0x31))
        {
            return true;
        }
        if (entry->m_instances[active].m_fighter != ref.fighter || !game::isRam(ref.fighter))
        {
            return true;
        }
        Fighter* f[2] = {ref.fighter, ref.partner};
        for (int i = 0; i < 2; i++)
        {
            if (f[i] == NULL)
            {
                continue;
            }
            const soModuleEnumeration* m = game::fighterModules(f[i]);
            if (m == NULL)
            {
                if (i == 0)
                {
                    return true;
                }
                continue;
            }
            int st = game::fighterStatus(m);
            // Status 0x01000000 is Brawl's uninitialized/teardown sentinel
            // during instance swaps (e.g. Zelda/Sheik, Samus/ZSS).
            if (st < 0 || st >= 0x1000 || st == game::kStatusFinal)
            {
                return true;
            }
            // Refuse mid-transform & revert actions verified in P+ 3.2.1 Fit*.pac:
            // Zelda (0x0D): 0x115/0x11B; Sheik (0x0E): 0x115/0x11E;
            // Samus (0x03): 0x126..0x12C; ZSS (0x18): 0x10D (taunt) / 0x120;
            // Bowser (0x0B): 0x122 (Giga revert); Wario (0x15): 0x130 (Wario-Man revert).
            if (i == 0
                && ((kind == 0x0D && (st == game::kStatusSpecialLw || st == 0x11B))
                    || (kind == 0x0E && (st == game::kStatusSpecialLw || st == 0x11E))
                    || (kind == 0x03 && st >= 0x126 && st <= 0x12C)
                    || (kind == 0x18 && (st == 0x10D || st == 0x120))
                    || (kind == 0x0B && st == 0x122)
                    || (kind == 0x15 && st == 0x130)))
            {
                return true;
            }
        }
        return false;
    }

    // True while any fighter holds or executes a Final Smash technique archive
    // (Fit*Final.pac in FighterTechqniq, which snapshot.cpp excludes from kRules).
    static bool finalTechniqueActive()
    {
#ifdef __MWERKS__
        ftManager* mgr = g_ftManager;
        if (!game::isRam(mgr))
        {
            return false;
        }
        if (mgr->m_finalStatus != -1 || mgr->m_finalEntryId != -1)
        {
            return true;
        }
        u32 fn = game::code_probe::relAddr(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText,
                                           addrs::rel::kFtManagerIsProcessTechnique);
        if (game::isRam(reinterpret_cast<const void*>(fn)) && *reinterpret_cast<const u32*>(fn) == 0x9421FFE0u)
        {
            typedef bool (*TechFn)(ftManager*);
            return reinterpret_cast<TechFn>(fn)(mgr);
        }
#endif
        return false;
    }

    static bool anyFighterUnsafe(int expectedEntries)
    {
        if (finalTechniqueActive())
        {
            return true;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        if (n != expectedEntries)
        {
            return true;
        }
        for (int i = 0; i < n; i++)
        {
            if (transformed(refs[i]))
            {
                return true;
            }
        }
        return false;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool soundThreadBusy()
    {
#ifdef __MWERKS__
        typedef u32 (*SndIdleFn)(void*);
        static const SndIdleFn kSndThreadIdle = reinterpret_cast<SndIdleFn>(addrs::dol::kSndThreadIdle);
        void* sys = *reinterpret_cast<void* const*>(addrs::dol::kSndSystemPtr);
        if (!game::isRam(sys) || !game::isRam(reinterpret_cast<void*>(game::wordAt(sys, 0xB98))))
        {
            return false;
        }
        return kSndThreadIdle(sys) == 0u;
#else
        return false;
#endif
    }

    // NULL if a save or load may run now, else why not.
    static const char* blocked(const game::MatchState& m)
    {
        if (!s_known)
        {
            return "unknown memory layout";
        }
        if (s_modeBlocked)
        {
            return "savestates disabled in mode";
        }
        bool replayOn = game::replayActive();
        if (!m.running || (!m.training && !replayOn) || m.paused)
        {
            return "not in a running Training match";
        }
        if (lab::savestateBusy() || game::otherStopBits() != 0)
        {
            return "busy";
        }
        ftManager* manager = g_ftManager;
        int entries = game::isRam(manager) ? static_cast<int>(manager->getEntryCount()) : 0;
        int cpus = replayOn ? (entries - 1) : trainingCpus();
        if (!game::isRam(manager) || (entries != 2 && entries != 3) || (!replayOn && (cpus < 1 || cpus > 2 || cpus + 1 != entries)))
        {
            return "needs 2 or 3 fighters";
        }
        if (anyFighterUnsafe(entries))
        {
            return "transformation or Final Smash";
        }
        if (loadingFiles() || soundThreadBusy())
        {
            return "files loading";
        }
        return NULL;
    }

    // ---- save and load ----------------------------------------------------

    static const u32 kStopStatusSeCode[] = {
        0x7C641B78, // mr r4,r3
        0x3C60805A, // lis r3,0x805A
        0x806301D0, // lwz r3,0x1D0(r3)   g_sndSystem
        0x38A00000, // li r5,0
        0x80840038  // lwz r4,0x38(r4)    the status sound's handle
    };

    static void stopStatusSound(Fighter* f)
    {
        const soModuleEnumeration* m = f != NULL ? game::fighterModules(f) : NULL;
        if (m == NULL || !game::isRam(m->m_soundModule))
        {
            return;
        }
        const u32* vtable = reinterpret_cast<const u32*>(game::wordAt(m->m_soundModule, 0));
        if (!game::isRamWord(vtable, kStopStatusSeSlot * 4u))
        {
            return;
        }
        const u32* code = reinterpret_cast<const u32*>(vtable[kStopStatusSeSlot]);
        if ((reinterpret_cast<u32>(code) & 3u) != 0u
            || !game::isRamSpan(reinterpret_cast<u32>(code), sizeof(kStopStatusSeCode)))
        {
            return;
        }
        for (u32 i = 0; i < sizeof(kStopStatusSeCode) / sizeof(kStopStatusSeCode[0]); i++)
        {
            if (code[i] != kStopStatusSeCode[i])
            {
                return;
            }
        }
        reinterpret_cast<void (*)(void*)>(vtable[kStopStatusSeSlot])(m->m_soundModule);
    }

    // Revival platform effect handle in Rebirth's RA-Basic[3] (0x20000003,
    // ftStatusUniqProcessRebirth::exitStatus, 0x8087EC04-0x8087EC58): loading
    // a savestate over Rebirth would overwrite the handle without removing the
    // effect in ecMgr.
    static void clearRebirthEffect(Fighter* f)
    {
        enum { kRaRebirthEffect = 0x20000003 };
        const soModuleEnumeration* m = f != NULL ? game::fighterModules(f) : NULL;
        if (m == NULL || !game::isRam(m->m_statusModule) || !game::isRam(m->m_workManageModule)
            || !game::isRam(m->m_effectModule))
        {
            return;
        }
        if (m->m_statusModule->getStatusKind() != game::kStatusRebirth)
        {
            return;
        }
        int handle = m->m_workManageModule->getInt(kRaRebirthEffect);
        if (handle != 0)
        {
            m->m_effectModule->kill(handle, true, true);
            m->m_workManageModule->setInt(0, kRaRebirthEffect);
        }
    }

    // Before a load overwrites them: status sounds of the timeline we leave
    // (charging and other loops) and any active revival platform effect would
    // lose the handles that stop them.
    static void beforeLoadCopy()
    {
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            stopStatusSound(refs[i].fighter);
            stopStatusSound(refs[i].partner);
            clearRebirthEffect(refs[i].fighter);
            clearRebirthEffect(refs[i].partner);
        }
    }

    static float ms(u32 ticks)
    {
        return ticks * 1000.0f / 60750000.0f;
    }

    static void tell(int slot, int event, bool passing, const char* why)
    {
        if (s_listener != NULL)
        {
            s_listener(slot, event, passing, why);
        }
    }

    static void doSave(int slot, bool direct = false, bool isAuto = false)
    {
        bool isRec = (slot == kSlotRecording);
        lab::savestateCopying();
        game::trackerSuspend();
        bool allowEvict = !isRec || s_recAllowEvict;
        Result r = capture(slot, s_loop, allowEvict);
        game::trackerResume(false);
        if (r != kOk)
        {
            if (!isRec && slot >= 0 && slot < kMaxQuickSlots)
            {
                s_slotManual[slot] = false;
                if (slot == kSlotQuick)
                {
                    s_autoHeld = false;
                }
            }
            if (droppedOther())
            {
                u8 mask = droppedQuickMask();
                for (int s = 0; s < kMaxQuickSlots; s++)
                {
                    if ((mask & static_cast<u8>(1u << s)) != 0u)
                    {
                        s_slotManual[s] = false;
                        if (s == kSlotQuick)
                        {
                            s_autoHeld = false;
                        }
                    }
                }
            }
            s_refusals++;
            TM_LOG("savestate: %ssave refused: %s\n", isRec ? "recording state " : "", resultText(r));
            if (!direct && !isRec && !isAuto)
            {
                sound(game::kSoundError);
                saveFailed(r);
            }
            tell(slot, kEventRefused, false, resultText(r));
            return;
        }
        s_saves++;
        if (!isRec && slot == kSlotQuick && !isAuto)
        {
            s_autoHeld = false;
        }
        if (!direct && !isRec && slot >= 0 && slot < kMaxQuickSlots && !isAuto)
        {
            s_slotManual[slot] = true;
        }
        int availSlots = slotCount();
        if (availSlots > 0 && s_selectedSlot >= availSlots)
        {
            s_selectedSlot = kSlotQuick;
        }
        cpu::driverSaved(slot);
        cpu::optionsSaved(slot);
        traceTop('S');
        const SlotInfo& info = slotInfo(slot);
#ifdef TM_PERF
        TM_LOG("savestate: %ssaved frame %u: %u bytes in %u segments (without fighter free space %u), slot %u, "
               "copy %.2f ms, maxIrqOff %.3f ms (%u ticks), stored %u B%s\n",
               isRec ? "recording state " : "", info.frame, info.bytes, info.segments, info.setBytesV3,
               info.capacity, ms(info.saveTicks), ms(info.saveMaxIrqOffTicks), info.saveMaxIrqOffTicks,
               info.storedBytes, droppedOther() ? "; quick state dropped for room" : "");
#else
        TM_LOG("savestate: %ssaved frame %u: %u bytes in %u segments (without fighter free space %u), slot %u, "
               "copy %.2f ms, stored %u B%s\n",
               isRec ? "recording state " : "", info.frame, info.bytes, info.segments, info.setBytesV3,
               info.capacity, ms(info.saveTicks), info.storedBytes,
               droppedOther() ? "; quick state dropped for room" : "");
#endif
        savedFeedback();
        if (isRec && droppedOther())
        {
            u8 dm = droppedQuickMask();
            bool droppedManual = false;
            for (int s = 0; s < kMaxQuickSlots; s++)
            {
                if ((dm & (1u << s)) != 0u)
                {
                    if (s_slotManual[s])
                    {
                        droppedManual = true;
                    }
                    s_slotManual[s] = false;
                    if (s == kSlotQuick)
                    {
                        s_autoHeld = false;
                    }
                }
            }
            if (droppedManual)
            {
                refusal("State cleared:\nno room beside\nthe recording");
            }
        }
        tell(slot, kEventSaved, false, NULL);
    }

    // Human or CPU as the match was set up (gmGlobalModeMelee +0x98 + 0x5C
    // per player, +1: 0 human, 1 CPU). Not the fighter's operation type: it
    // says human for a CPU whose AI the lab switched off.
    static bool setupCpu(int player)
    {
        GameGlobal* g = g_GameGlobal;
        if (player < 0 || player > 3 || !game::isRam(g) || !game::isRam(g->m_modeMelee))
        {
            return false;
        }
        return game::byteAt(g->m_modeMelee, 0x98 + 0x5C * player + 1) == 1;
    }

    static void addRandomPercent()
    {
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        for (int i = 0; i < n; i++)
        {
            u32 most = settings().recording.randomPercent[setupCpu(refs[i].playerNo) ? main::kSideCpu : main::kSideHuman];
            if (most > kMaxRandomPercent)
            {
                most = kMaxRandomPercent;
            }
            if (most != 0)
            {
                float d = game::damage(refs[i]) + static_cast<float>(nextRandom() % (most + 1));
                game::setDamage(refs[i], d > 999.0f ? 999.0f : d);
            }
        }
    }

    static void doLoad(int slot, bool direct = false)
    {
        bool isRec = (slot == kSlotRecording);
        lab::savestateCopying();
        game::trackerSuspend();
        Result r = restore(slot, beforeLoadCopy);
        game::trackerResume(r == kOk);
        if (r != kOk)
        {
            s_refusals++;
            TM_LOG("savestate: %sload refused: %s\n", isRec ? "recording state " : "", resultText(r));
            if (!direct && !isRec)
            {
                sound(game::kSoundError);
                loadFailed(r);
            }
            tell(slot, kEventRefused, false, resultText(r));
            return;
        }
        s_loads++;
        if (!s_replaySession && shouldReseedRngOnLoad(slot, direct, settings().recording.savestateRng))
        {
            reseedGameRng();
        }
        cpu::driverLoaded(slot);
        cpu::optionsLoaded(slot);
        lab::savestateLoaded();
        if (!direct && !s_replaySession && !(isRec && s_recSkipRandom))
        {
            addRandomPercent();
        }
        if (isRec)
        {
            s_recSkipRandom = false;
        }
        traceTop('L');
        const SlotInfo& info = slotInfo(slot);
#ifdef TM_PERF
        TM_LOG("savestate: %sloaded frame %u (load %u): copy %.2f ms, checksum %.2f ms, maxIrqOff %.3f ms (%u ticks)\n",
               isRec ? "recording state " : "", info.frame, s_loads, ms(info.loadTicks),
               ms(info.checkTicks), ms(info.loadMaxIrqOffTicks), info.loadMaxIrqOffTicks);
#else
        TM_LOG("savestate: %sloaded frame %u (load %u): copy %.2f ms, checksum %.2f ms\n",
               isRec ? "recording state " : "", info.frame, s_loads, ms(info.loadTicks),
               ms(info.checkTicks));
#endif
        if (s_feedback != kQuiet && !s_replaySession)
        {
            sound(game::kSoundBack);
        }
        tell(slot, kEventLoaded, false, NULL);
    }

    // Refusals that go away by themselves (the next pass may succeed).
    static bool passing(const char* why)
    {
        return game::sameString(why, "not in a running Training match") || game::sameString(why, "busy")
               || game::sameString(why, "files loading");
    }

    // Returns true if the request was consumed (completed or permanently refused),
    // false if blocked by a transient passing(why) condition so menu requests defer.
    static bool run(int request, const game::MatchState& m, int slot, int feedback)
    {
        bool isRec = (slot == kSlotRecording);
        s_feedback = feedback;
        const char* why = blocked(m);
        if (why == NULL && request == kLoad && !slotInfo(slot).valid)
        {
            why = "no state saved";
        }
        if (why != NULL)
        {
            bool pass = passing(why);
            s_refusals++;
            TM_LOG("savestate: %s%s refused: %s\n", isRec ? "recording state " : "",
                   request == kSave ? "save" : "load", why);
            if (!isRec)
            {
                if (!pass)
                {
                    sound(game::kSoundError);
                }
                if (game::sameString(why, "needs 2 or 3 fighters"))
                {
                    refusal(request == kSave ? "Cannot save:\nneeds 2-3 fighters" : "Cannot load:\nneeds 2-3 fighters");
                }
                else if (game::sameString(why, "transformation or Final Smash"))
                {
                    refusal(request == kSave ? "Cannot save:\ntransformed"
                                             : "Cannot load:\ntransformed");
                }
                else if (game::sameString(why, "unknown memory layout"))
                {
                    refusal(request == kSave ? "Cannot save:\nunknown version"
                                             : "Cannot load:\nunknown version");
                }
                if (request == kSave && !pass)
                {
                    s_lockout = kLockout;
                }
            }
            tell(slot, kEventRefused, pass, why);
            return !pass;
        }
        if (request == kSave)
        {
            doSave(slot);
        }
        else
        {
            doLoad(slot);
        }
        // Lock the D-pad out for kLockout frames after a save (not after a load).
        if (!isRec && request == kSave)
        {
            s_lockout = kLockout;
        }
        return true;
    }

    static bool run(int request, const game::MatchState& m, int feedback)
    {
        int slot = s_selectedSlot;
        if (slot < 0 || slot >= kMaxQuickSlots)
        {
            slot = kSlotQuick;
        }
        return run(request, m, slot, feedback);
    }

    // Take a silent initial state on the first live frame so D-pad Left works
    // immediately before any manual save.
    static void autoSave(const game::MatchState& m)
    {
        if (slotInfo(kSlotQuick).valid)
        {
            s_autoDone = true;
            return;
        }
#ifdef __MWERKS__
        // When AssistFigureResource is free for Brawl's initial 1-Assist
        // preload (PokemonResource holds extra+extra2) and at least one
        // non-Resetti Assist Trophy is enabled, wait for that initial Assist
        // archive to queue & finish (capped at frame 120) so Skip Ready... Go!
        // autoSave never races the Assist archive load.
        if (m.training && !main::extraUsesHeap(static_cast<u32>(Heaps::AssistFigureResource)))
        {
            bool anyAssist = true;
            if (game::isRam(g_GameGlobal) && game::isRam(g_GameGlobal->m_modeMelee))
            {
                // record::attach() already cleared m_mrResetti in Training.
                const u32* sw = reinterpret_cast<const u32*>(&g_GameGlobal->m_modeMelee->m_meleeInitData.m_itSwitch.m_assist);
                anyAssist = (*sw & 0x07FFFFFFu) != 0u;
            }
            itManager* mgr = itManager::getInstance();
            if (anyAssist && game::isRam(mgr) && mgr->m_frameCount < 120u
                && *reinterpret_cast<const u8*>(reinterpret_cast<u32>(mgr) + 0x149Fu) != 0u
                && *reinterpret_cast<const u16*>(reinterpret_cast<u32>(mgr) + 0x10BEu) == 0xFFFFu)
            {
                return;
            }
        }
#endif
        const char* why = blocked(m);
        if (why != NULL)
        {
            if (!passing(why))
            {
                s_autoDone = true;
                TM_LOG("savestate: no match-start state: %s\n", why);
            }
            return;
        }
        s_autoDone = true;
        s_feedback = kQuiet;
        doSave(kSlotQuick, false, true);
        s_autoHeld = slotInfo(kSlotQuick).valid;
        if (s_autoHeld)
        {
            TM_LOG("savestate: match-start state taken at frame %u\n", slotInfo(kSlotQuick).frame);
        }
    }

    static void runRecording(const game::MatchState& m)
    {
        int rec = s_recRequest;
        s_recRequest = kNone;
        run(rec, m, kSlotRecording, s_recFeedback ? kSounds : kQuiet);
    }

    // ---- input -------------------------------------------------------------

    // D-pad directions bound to Load State and Save State (none while the lab
    // menu or a blocking modal is open, since the D-pad navigates the modal).
    u32 boundBits()
    {
        u32 bits = 0;
        if (s_modeBlocked || lab::menuOpen() || ui::settingsModalOpen() || (main::extraDrill(0u, NULL) & 2u) != 0u)
        {
            return 0;
        }
        if (settings().controls.dpadLeft == kLeftLoadState)
        {
            bits |= kDpadLeft;
        }
        if (settings().controls.dpadRight == kRightSaveState)
        {
            bits |= kDpadRight;
        }
        return bits;
    }

    u32 rawSystemHeld(int port)
    {
        return (port >= 0 && port < kPorts) ? s_prevHeld[port] : 0u;
    }

    static void hide(gfPadStatus* pads, u32 mask, const game::MatchState& m)
    {
        if (mask == 0)
        {
            return;
        }
        bool allowMinus = !lab::minusBoundToFrameAdvance(m);
        for (int i = 0; i < kPorts; i++)
        {
            if (!game::padConnectedInMatch(i, pads[i]))
            {
                continue;
            }
            gfPadStatus& pad = pads[i];
            if (pad.m_controllerType == gfPadType::WIIMOTE
                && (!allowMinus || (pad.m_buttonsCurrentFrame.bits & game::kPadWiiMinus) == 0))
            {
                continue;
            }
            game::clearPadBits(pad, mask);
        }
    }

    // The slot lives in the heaps a third and fourth fighter load into, and
    // Training adds them right after its pause closes with No. of CPUs raised.
    // Release Fighter3Resource/Fighter3Resource2 when raising 1 -> 2 CPUs so
    // Fighter 3 loads cleanly (then 3P savestates can re-take Fighter4Resource
    // + Fighter4Resource2); always release everything when raising to 3 CPUs (4P).
    static void giveUpForMoreFighters(const game::MatchState& m)
    {
        if (!holdingBuffers() || !m.running)
        {
            return;
        }
        int cpus = m.training ? trainingCpus() : 0;
        u32 entries = game::isRam(g_ftManager) ? g_ftManager->getEntryCount() : 0u;
        bool need4pRelease = (m.training && cpus > 2) || entries > 3u;
        bool need3pRelease = holdingFighter3Chunks() && ((m.training && cpus > 1) || entries > 2u);
        if (need4pRelease || need3pRelease)
        {
            // read before release() clears it
            bool hadRecording = recordingStateValid() || s_recRequest != kNone;
            bool hadManual = anyManualQuick();
            release();
            TM_LOG("savestate: No. of CPUs raised: state cleared\n");
            if (hadManual || hadRecording)
            {
                refusal("State cleared:\ntoo many CPUs");
            }
            s_autoHeld = false;
            s_menuRequest = kNone;
            s_recRequest = kNone;
            s_heldRight = 0;
            s_holdUsed = false;
            s_effectiveBound = 0;
            clearManualFlags();
            s_selectedSlot = kSlotQuick;
            if (hadRecording)
            {
                tell(kSlotRecording, kEventRefused, false, "needs 2 or 3 fighters");
            }
        }
    }

    static void onSystemPads(gfPadStatus* pads)
    {
        s_loop++;
        if (s_lockout > 0)
        {
            s_lockout--;
        }
        game::MatchState m = game::matchState();
        giveUpForMoreFighters(m);
        bool stalled = false;
        if (m.running)
        {
            traceTop(' ');
            stalled = parkTop();
        }
        heldPads(pads);
        bool allowMinus = !lab::minusBoundToFrameAdvance(m);
        u32 held = 0;
        u32 pressed = 0;
        for (int i = 0; i < kPorts; i++)
        {
            if (!game::padConnectedInMatch(i, pads[i]))
            {
                s_prevHeld[i] = 0;
                s_prevType[i] = 0xFF;
                continue;
            }
            u8 type = static_cast<u8>(pads[i].m_controllerType);
            u32 now = pads[i].m_buttonsCurrentFrame.bits;
            u32 edge = type == s_prevType[i] ? (now & ~s_prevHeld[i]) : 0;
            s_prevHeld[i] = now;
            s_prevType[i] = type;
            if (!game::dpadModifierReady(type, now, allowMinus))
            {
                continue;
            }
            held |= now;
            pressed |= edge;
        }
        int request = kNone;
        bool fromDpad = false;
#if TM_TEST_TELEMETRY
        if (g_probe.request == kSave || g_probe.request == kLoad)
        {
            request = g_probe.request;
        }
        g_probe.request = kNone;
#endif
        bool live = m.running && (m.training || game::replayActive()) && !m.paused;
        if (live)
        {
            bool olimarDpad = lab::olimarDpadActive(m);
            u32 bound = (s_replaySession || lab::comboLHeldOnPads(pads) || (main::extraDrill(0, NULL) & 4u) != 0u
                         || olimarDpad)
                            ? 0u
                            : boundBits();
            s_effectiveBound = bound;
            s_heldRight = (bound & kDpadRight) && (held & kDpadRight) ? s_heldRight + 1 : 0;
            if (s_heldRight == 0)
            {
                s_holdUsed = false;
            }
            // One save per hold.
            if (request == kNone && s_lockout == 0)
            {
                if (s_heldRight >= kSaveHold && !s_holdUsed)
                {
                    request = kSave;
                    s_holdUsed = true;
                }
                else if ((bound & kDpadLeft) && (pressed & kDpadLeft))
                {
                    request = kLoad;
                    fromDpad = true;
                }
            }
            if (s_recRequest != kNone)
            {
                runRecording(m);
                stalled = true;
            }
            if (m.training && !s_modeBlocked && !s_autoDone && request == kNone && s_menuRequest == kNone)
            {
                autoSave(m);
                stalled |= s_autoDone;
            }
            int feedback = kFlash;
            bool fromMenu = false;
            if (request == kNone && s_menuRequest != kNone)
            {
                request = s_menuRequest;
                feedback = kSounds;
                fromMenu = true;
            }
            if (request == kLoad && fromDpad)
            {
                const record::DpadLoadRoute route = record::dpadLoadAction(s_selectedSlot);
                if (route == record::kDpadLoadRecordingExact)
                {
                    run(kLoad, m, kSlotRecording, feedback);
                    stalled = true;
                    request = kNone;
                }
                else if (route == record::kDpadLoadRecordingLite)
                {
                    record::triggerDpadLiteRestore();
                    request = kNone;
                }
                else if (route == record::kDpadLoadSkip)
                {
                    request = kNone;
                }
            }
            if (request != kNone)
            {
                bool consumed = run(request, m, feedback);
                if (fromMenu && consumed)
                {
                    s_menuRequest = kNone;
                }
                stalled = true;
            }
            // Not in the system pads the debug pads are copied from: the pad
            // thread refreshes those only when it samples, so a change made
            // there can be what the next pass reads back as the controller.
            hide(pads, bound, m);
        }
        else
        {
            s_effectiveBound = 0;
            s_heldRight = 0;
            if (request != kNone)
            {
                run(request, m, kFlash);
            }
            if (s_recRequest != kNone)
            {
                runRecording(m);
            }
        }
        if (stalled)
        {
            forgetStall();
        }
    }

    void onPads(u32 phase, gfPadStatus* pads)
    {
        if (phase == iface::kPadsSystem)
        {
            onSystemPads(pads);
            return;
        }
        game::MatchState m = game::matchState();
        if (m.running && (m.training || game::replayActive()) && !m.paused)
        {
            hide(pads, s_effectiveBound & boundBits(), m);
        }
    }

    void onRender(const game::MatchState& m)
    {
        if (!s_flash || !m.running || s_loop == s_flashLoop)
        {
            return;
        }
        u32 frame = s_loop - s_flashLoop - 1;
        if (frame >= kFlashFrames)
        {
            s_flash = false;
            return;
        }
        gfx::begin();
        gfx::fillRect(0.0f, 0.0f, 640.0f, 480.0f, 0xDCE8FF00u | kFlashAlpha[frame]);
        gfx::end();
    }

    // ipPadButton in the human's input object (+0xC): read while holding
    // each D-pad direction in a match, D-pad left gives 0x2000 | 0x800 (side
    // taunt, left) and right 0x4000 | 0x800, besides direction bits.
    enum {
        kInputButtons = 0x0C,
        kTauntSide = 0x800,
        kTauntLeft = 0x2000,
        kTauntRight = 0x4000,
        kAppealAll = (1 << 10) | (1 << 11) | (1 << 12) | (1 << 13) | (1 << 14)
    };

    // The D-pad is hidden in the debug and game pads, but the fighters'
    // controls also come from the system pads, which the pad thread refreshes
    // on its own (hiding it there would hide it from our next reading too),
    // so a bound direction's taunt is taken out of the human's controls here.
    void onFighterInput(const iface::FighterInput* call)
    {
        cpu::Owner who;
        if (!cpu::findOwner(call->input, call->entryId, who) || who.cpu || who.sub)
        {
            return;
        }
        game::MatchState m = game::matchState();
        if (!m.running || (!m.training && !game::replayActive()) || m.paused)
        {
            return;
        }
        u32 bound = s_effectiveBound & boundBits();
        if (bound == 0)
        {
            return;
        }
        int port = game::playerPort(who.playerNo);
        if (static_cast<u32>(port) < kPorts
            && game::shouldStripWiiAppeal(s_prevType[port], s_prevHeld[port], !lab::minusBoundToFrameAdvance(m)))
        {
            u32* buttons = reinterpret_cast<u32*>(reinterpret_cast<u32>(call->input) + kInputButtons);
            *buttons &= ~kAppealAll;
        }
    }

#pragma force_active on
    void requestSave()
    {
        if (!s_modeBlocked)
        {
            s_menuRequest = kSave;
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool directReady(int slot, bool needValid)
    {
        game::MatchState m = game::matchState();
        if (!m.running || !s_known || slot < 0 || slot >= kSlotCount || loadingFiles() || soundThreadBusy()
            || (needValid && !slotInfo(slot).valid))
        {
            return false;
        }
        ftManager* manager = g_ftManager;
        int entries = game::isRam(manager) ? static_cast<int>(manager->getEntryCount()) : 0;
        return entries > 0 && !anyFighterUnsafe(entries);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    bool captureDirect(int slot)
    {
        if (!directReady(slot, false))
        {
            return false;
        }
        u32 prevSaves = s_saves;
        s_feedback = kQuiet;
        doSave(slot, true);
        forgetStall();
        return s_saves != prevSaves && slotInfo(slot).valid;
    }

    bool restoreDirect(int slot)
    {
        if (!directReady(slot, true))
        {
            return false;
        }
        u32 prevLoads = s_loads;
        s_feedback = kQuiet;
        doLoad(slot, true);
        forgetStall();
        return s_loads != prevLoads;
    }

    void dropDirectSlot(int slot)
    {
        if (slot >= 0 && slot < kSlotCount)
        {
            invalidate(slot);
        }
    }

    void requestLoad()
    {
        if (!s_modeBlocked)
        {
            s_menuRequest = kLoad;
        }
    }

    bool hasQuickState()
    {
        return slotHasState(s_selectedSlot);
    }

    void setModeBlocked(bool blocked)
    {
        s_modeBlocked = blocked;
        if (blocked)
        {
            s_autoDone = true;
            s_menuRequest = kNone;
            s_recRequest = kNone;
            s_heldRight = 0;
            s_holdUsed = false;
            s_effectiveBound = 0;
        }
        else if (!slotInfo(kSlotQuick).valid)
        {
            s_autoDone = false;
        }
    }
#pragma force_active reset

#ifdef __MWERKS__
#pragma force_active on
#endif
    int slotCount()
    {
        if (!s_known || s_modeBlocked)
        {
            return 0;
        }
        u32 bankCap = holdingBuffers() ? bankCapacityBytes() : probeEligibleBankBytes();
        return computeSlotCount(bankCap, dataBaselineBytes(), maxObservedSlotBytes());
    }

    int selectedSlot()
    {
        return s_selectedSlot;
    }

    bool selectSlot(int slot)
    {
        int count = slotCount();
        if (slot < 0 || slot >= count)
        {
            return false;
        }
        s_selectedSlot = slot;
        return true;
    }

    bool slotHasState(int slot)
    {
        return slot >= 0 && slot < kMaxQuickSlots && s_slotManual[slot] && slotInfo(slot).valid;
    }

    bool slotReady(int slot)
    {
        return slot >= 0 && slot < kMaxQuickSlots && slotInfo(slot).valid;
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    TmsResult slotSdOp(int slot, bool load)
    {
        if (!s_known || s_modeBlocked)
        {
            return kTmsErrInvalidArg;
        }
        if (load)
        {
            int count = slotCount();
            if (slot < 0 || slot >= kMaxQuickSlots || (count > 0 && slot >= count))
            {
                return kTmsErrInvalidArg;
            }
        }
        else if (!slotReady(slot))
        {
            return kTmsErrInvalidArg;
        }
        TmsOpArgs args;
        args.arg = slot;
        args.loopPass = s_loop;
        args.outMsg = NULL;
        args.notify = true;
        TmsResult r = static_cast<TmsResult>(main::extraTmsOp(load ? 14u : 13u, &args));
        if (load)
        {
            u8 dm = droppedQuickMask();
            if (r != kTmsOk && slot >= 0 && slot < kMaxQuickSlots && !slotInfo(slot).valid)
            {
                dm |= static_cast<u8>(1u << slot);
            }
            for (int v = 0; v < kMaxQuickSlots; v++)
            {
                if ((dm & (1u << v)) != 0u)
                {
                    s_slotManual[v] = false;
                    if (v == kSlotQuick)
                    {
                        s_autoHeld = false;
                    }
                    record::invalidateQuickMark(v);
                }
            }
        }
        if (load && r == kTmsOk)
        {
            s_slotManual[slot] = true;
            if (slot == kSlotQuick)
            {
                s_autoHeld = false;
            }
            s_selectedSlot = slot;
            cpu::driverResetSaved(slot);
            cpu::optionsResetSaved(slot);
            record::invalidateQuickMark(slot);
        }
        return r;
    }

#ifndef __MWERKS__
    const char* tmsResultMessage(TmsResult r)
    {
        const char* msg = NULL;
        TmsOpArgs args = {static_cast<int>(r), 0u, &msg, false};
        main::extraTmsOp(15u, &args);
        return msg != NULL ? msg : "Savestate SD error";
    }
#endif

    bool modeBlocked()
    {
        return s_modeBlocked;
    }

    void setListener(Listener listener)
    {
        s_listener = listener;
    }

    void requestRecordingSave(bool feedback, bool allowEvict)
    {
        s_recRequest = kSave;
        s_recFeedback = feedback;
        s_recAllowEvict = allowEvict;
    }

    void requestRecordingLoad(bool feedback, bool skipRandom)
    {
        s_recRequest = kLoad;
        s_recFeedback = feedback;
        s_recSkipRandom = skipRandom;
    }

    bool recordingStateValid()
    {
        return slotInfo(kSlotRecording).valid;
    }

    void dropRecordingState()
    {
        invalidate(kSlotRecording);
    }

#pragma force_active on
    void resetForSwap()
    {
        release();
        s_autoDone = false;
        s_autoHeld = false;
        s_selectedSlot = kSlotQuick;
        clearManualFlags();
        s_menuRequest = kNone;
        s_recRequest = kNone;
        s_heldRight = 0;
        s_holdUsed = false;
        s_effectiveBound = 0;
        s_lockout = 0;
        s_flash = false;
        TM_LOG("savestate: cleared for fighter swap; match-start auto-save re-armed\n");
    }
#pragma force_active reset

    void attach(bool replaySession)
    {
        s_known = layoutKnown();
        s_replaySession = replaySession;
        s_modeBlocked = false;
        s_loop = 0;
        s_heldRight = 0;
        s_holdUsed = false;
        s_effectiveBound = 0;
        s_lockout = 0;
        s_menuRequest = kNone;
        s_recRequest = kNone;
        s_flash = false;
        s_autoDone = false;
        s_autoHeld = false;
        s_selectedSlot = kSlotQuick;
        clearManualFlags();
        s_saves = s_loads = s_refusals = 0;
        memset(s_prevHeld, 0, sizeof(s_prevHeld));
        memset(s_prevType, 0xFF, sizeof(s_prevType));
        probeReset();
        s_random = OSGetTick() | 1;
#if TM_TEST_TELEMETRY
        TM_LOG("savestate: test block at %08x; layout %s\n", &g_probe, s_known ? "known" : "UNKNOWN");
#else
        TM_LOG("savestate: layout %s\n", s_known ? "known" : "UNKNOWN");
#endif
    }

    void detach()
    {
        s_modeBlocked = false;
        s_effectiveBound = 0;
        s_holdUsed = false;
        bool held = holdingBuffers();
        release(true);
        TM_LOG("savestate: %u saves, %u loads, %u refused; slot %s\n", s_saves, s_loads, s_refusals,
               held ? "freed" : "never taken");
    }
}
}
