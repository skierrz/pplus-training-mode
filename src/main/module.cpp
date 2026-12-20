#include "main/module.h"

#include <cstdarg>
#include <cstdio>
#ifdef __MWERKS__
#include <OS/OSCache.h>
#include <it/it_manager.h>
#endif
#include <string.h>
#include <types.h>

#include "main/cpu/actions.h"
#include "main/cpu/cpu.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/extra.h"
#include "main/game/code_menu.h"
#include "main/game/brep_tramp.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/match_log.h"
#include "main/game/overlays.h"
#include "main/game/replay_takeover.h"
#include "main/game/tracker.h"
#include "main/game/training_controller.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/record/record.h"
#include "main/savestate/savestate.h"
#include "main/services.h"
#include "main/settings.h"
#include "main/storage/notice.h"
#include "main/storage/storage.h"
#include "main/ui/lab_menu.h"
#include "main/ui/match_hud.h"
#include "main/ui/pages/pages.h"
#include "main/ui/settings_modal.h"
#include "shared/drill_session.h"
#include "shared/game/code_menu.h"
#include "shared/game/code_probe.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/perf.h"
#include "shared/pplus_addrs.h"
#include "shared/replay_bridge.h"
#include "shared/version.h"

#ifdef TM_PERF
#include "main/gfx/text.h"
#include "main/savestate/snapshot.h"
#endif

namespace tm {
namespace main {
    static void ignoreLog(const char*, ...)
    {
    }

    static u8* noSettings()
    {
        return NULL;
    }

    enum SessionMode {
        kSessionTraining = 0,
        kSessionVsReadOnly = 1,
        kSessionReplay = 2
    };

    static const iface::Services kNoServices = {ignoreLog, noSettings};
    static iface::Interface* s_iface = NULL;
    static SessionMode s_sessionMode = kSessionTraining;
    static bool s_vsPrevRan = false;

#pragma force_active on
    const iface::Services& services()
    {
        return s_iface != NULL ? s_iface->services : kNoServices;
    }
#pragma force_active reset

#ifdef __MWERKS__
    void logf(const char* fmt, ...)
    {
#ifdef TM_PERF
        perf::add(perf::kCountLogs, 1);
#endif
        if (s_iface == NULL)
        {
            return;
        }
        char buf[512];
        va_list args;
        va_start(args, fmt);
        int n = vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        buf[sizeof(buf) - 1] = '\0';
        if ((n < 0 || static_cast<u32>(n) >= sizeof(buf)) && fmt != NULL)
        {
            u32 flen = static_cast<u32>(strlen(fmt));
            if (flen > 0u && fmt[flen - 1u] == '\n')
            {
                buf[sizeof(buf) - 2] = '\n';
            }
        }
        s_iface->services.log("[" TM_PLUGIN_NAME "] %s", buf);
    }
#endif

#ifdef TM_PERF
    // The frame's end for the match module's sections, and the calibration
    // the test script asks for (savestate/snapshot.cpp).
    static void perfOnRender()
    {
        perf::Block* bp = perf::blockPtr();
        if (bp == NULL)
        {
            return;
        }
        perf::Block& b = *bp;
        if ((b.control & perf::kControlCalibrate) != 0)
        {
            b.control &= ~static_cast<u32>(perf::kControlCalibrate);
            savestate::perfCalibrate();
            u32 t[3];
            gfx::perfTextCalibrate(t);
            TM_LOG("perf: calibrate text ticks: print200=%u glyph200=%u prepare50=%u\n", t[0], t[1], t[2]);
        }
        if ((b.control & perf::kControlDamageSlot) != 0)
        {
            u32 how = (b.control >> 8) & 0xFF;
            b.control &= ~static_cast<u32>(perf::kControlDamageSlot | 0xFF00);
            savestate::perfDamageSlot(how);
        }
        if ((b.control & perf::kControlInvalidRead) != 0)
        {
            b.control &= ~static_cast<u32>(perf::kControlInvalidRead);
            static const u32 kAddrs[4] = {0x00000010, 0x7E000010, 0x81800010, 0x94000010};
            for (u32 i = 0; i < 4; i++)
            {
                u32 v = *reinterpret_cast<volatile const u32*>(kAddrs[i]);
                TM_LOG("perf: probe read of %08x gave %08x\n", kAddrs[i], v);
            }
        }
        perf::frameEnd();
    }
#endif

    static void onRender(u32 call)
    {
        game::ScopedFighterCache fighterCache;
        game::MatchState match = game::matchState();
        game::logMatchChange(match, call);
        // The frame just drawn goes to the trackers, displays and drills before
        // we draw, so what it causes is on its own picture; a frame held by
        // frame advance or Training's pause is handed over once
        // (game/tracker.h).
        {
            TM_PERF_SCOPE(kTrackerHandOver);
            game::trackerHandOver();
        }
        // Draw the save flash first so the HUD and overlays render above it.
        if (s_sessionMode == kSessionTraining || (s_sessionMode == kSessionReplay && game::replayActive()))
        {
            TM_PERF_SCOPE(kSavestateRender);
            savestate::onRender(match);
        }
        {
            TM_PERF_SCOPE(kLabRender);
            lab::onRender(call, match);
        }
        if (s_sessionMode == kSessionTraining && match.running && !match.paused && !lab::menuOpen()
            && !ui::settingsModalOpen() && record::hudVisible())
        {
            TM_PERF_SCOPE(kRecordHud);
            gfx::begin();
            record::drawHud();
            gfx::end();
        }
        {
            TM_PERF_SCOPE(kExtraRender);
            extraRender(call, match);
        }
        // after everything that asks for the match timer or damage HUD hiding
        if (s_sessionMode == kSessionTraining || s_sessionMode == kSessionReplay)
        {
            TM_PERF_SCOPE(kMatchHud);
            extraMatchHud(3u, 0, &match);
        }
        if (s_sessionMode != kSessionVsReadOnly)
        {
            TM_PERF_SCOPE(kStorage);
            storage::onRender(match);
        }
#ifdef TM_PERF
        perfOnRender();
#endif
    }

    // Savestates run at the top of the main loop, before the lab sees the pads.
    static void onPads(u32 phase, gfPadStatus* pads)
    {
        if (phase == iface::kPadsGame)
        {
            TM_PERF_SCOPE(kPadsDamage);
            main::extraTrainingDamageStep(game::matchState());
        }
        {
            TM_PERF_SCOPE(kPadsSavestate);
            savestate::onPads(phase, pads);
        }
        {
            TM_PERF_SCOPE(kPadsLab);
            lab::onPads(phase, pads);
        }
    }

    static void (*s_recordPads)(u32, gfPadStatus*) = NULL;

    // In Training Mode, `extra` and `extra2` co-locate inside PokemonResource
    // (1,024 KiB), leaving AssistFigureResource (410 KiB) free for 26/27 native
    // Assist Trophies (all except Mr. Resetti, which loads into FighterTechqniq).
    // Always latch m_preloadPokemonTimer = -1 (0x116C) so unused 5-Pokemon
    // preloads never touch PokemonResource or churn g_mtRand. Only clear
    // itManager+0x149F = 0 if a custom modpack forced extra/extra2 onto
    // AssistFigureResource.
    static void skipTrainingItemPreload()
    {
#ifdef __MWERKS__
        if (!game::trainingGameMode())
        {
            return;
        }
        itManager* mgr = itManager::getInstance();
        if (!game::isRam(mgr))
        {
            return;
        }
        mgr->m_preloadPokemonTimer = -1;
        if (main::extraUsesHeap(static_cast<u32>(Heaps::AssistFigureResource)))
        {
            *reinterpret_cast<u8*>(reinterpret_cast<u32>(mgr) + 0x149Fu) = 0;
        }
        else
        {
            record::restoreAssistSwitchIfPreloaded();
        }
#endif
    }

    // What skipTrainingItemPreload changed, put back for any other match (a replay, Versus).
    // itManager is made once and kept for the rest of the boot (sora_melee creates it only while
    // its holder's +0x5A4 is null, 0x809AC8F8), and Brawl writes the Pokemon preload timer only
    // in its constructor and its clear (0, 0x809AC3C0 and 0x809AD26C), on a retry (0x3C) and as a
    // Poke Ball goes (0x10): never -1. So the -1 of a Training match stayed into the next match,
    // which then preloaded no Pokemon where the same match from boot preloads five (a replay
    // played after Training, bug report #895). +0x149F is 1 from itManager's creation
    // (0x809AC964) and nothing else in Brawl writes it.
    static void releaseTrainingItemPreload()
    {
#ifdef __MWERKS__
        itManager* mgr = itManager::getInstance();
        if (!game::isRam(mgr))
        {
            return;
        }
        if (mgr->m_preloadPokemonTimer == -1)
        {
            mgr->m_preloadPokemonTimer = 0;
            TM_LOG("main: Pokemon preload timer back to 0 (Training left -1)\n");
        }
        u8* assistPreload = reinterpret_cast<u8*>(reinterpret_cast<u32>(mgr) + 0x149Fu);
        if (*assistPreload == 0)
        {
            *assistPreload = 1;
            TM_LOG("main: assist preload back on (Training turned it off)\n");
        }
#endif
    }

    // While P+'s Code Menu is open (state 4), it pauses gfTaskScheduler and
    // masks pads; close our lab menu if open and keep every pad consumer
    // (recording, savestates, lab, drills) quiet until it closes.
    static void onPadsOuter(u32 phase, gfPadStatus* pads)
    {
        if (phase == iface::kPadsSystem)
        {
            skipTrainingItemPreload();
        }
        if (game::codeMenuOpen())
        {
            display::clearPendingPads();
            if (phase == iface::kPadsSystem && lab::menuOpen())
            {
                lab::closeMenu();
            }
            if (phase == iface::kPadsGame)
            {
                game::trackerStepRuns(false);
            }
            return;
        }
        if (s_recordPads != NULL)
        {
            s_recordPads(phase, pads);
        }
    }

    static void (*s_cpuInput)(const iface::FighterInput* call) = NULL;

    static void onFighterInput(const iface::FighterInput* call)
    {
        if (s_cpuInput != NULL)
        {
            TM_PERF_SCOPE(kInputCpu);
            s_cpuInput(call);
        }
        {
            TM_PERF_SCOPE(kInputSavestate);
            savestate::onFighterInput(call);
        }
        {
            TM_PERF_SCOPE(kInputLab);
            lab::onFighterInput(call);
        }
    }

    // Passive pad callback for opted-in local offline Versus: updates read-only
    // stick capture, fighter trackers, and Info Display clocks without masking
    // pads, opening the lab menu, freezing gameplay, or mutating fighters.
    static void onPadsReadOnly(u32 phase, gfPadStatus* pads)
    {
        if (phase != iface::kPadsGame)
        {
            return;
        }
        if (game::codeMenuOpen())
        {
            game::trackerStepRuns(false);
            return;
        }
        display::capturePads(pads);
        game::MatchState m = game::matchState();
        bool live = m.running && !m.paused && !game::heldByOthers() && game::otherStopBits() == 0u;
        {
            TM_PERF_SCOPE(kTrackerStep);
            game::trackerStep(live);
        }
        if (extraInfoWanted())
        {
            extraInfoStep(s_vsPrevRan);
        }
        s_vsPrevRan = live;
        game::trackerStepRuns(live);
    }

    // Brawl's HOME Menu archive is kept out of a replay match. sora_melee lifts its own ban and
    // preloads gfHomeMenu on every pause (Brawl Pause among them) and at the match's end: an
    // asynchronous read of /system/homebutton/home_eng.pac (0xD0260 bytes) and a 0x1D000 buffer
    // into Heaps::Network. After a takeover the archive was still there in the Vault (0xF6B80 of
    // 0x143800 used, largest free 0x2FC20), short of the costume reserve, so every replay after it
    // was refused with "Not enough memory for replay."
    // Dolphin's read takes about 40 frames and the scene's end cancels it; an emulator that reads
    // the disc at once (EmissaryRecomp) keeps it. Any ban bit makes the preload return at once,
    // and HOME on a Wii Remote shows the game's "cannot be used" icon. Bit 6 is the collection
    // viewer's (sora_menu_collect_viewer), never set in a match.
    static void banHomeMenu(bool ban)
    {
#ifdef __MWERKS__
        typedef int (*SetBanFn)(void*, u32, u32);
        void* menu = *reinterpret_cast<void* const*>(addrs::dol::kHomeMenuPtr);
        if (game::isRam(menu))
        {
            reinterpret_cast<SetBanFn>(addrs::dol::kHomeMenuSetBan)(menu, ban ? 1u : 0u, 6u);
        }
#else
        (void)ban;
#endif
    }

    // Two-phase sqReplay callback: strictly passive read-only observation while
    // watching (zero RNG/heap/pad mutations), transitioning cleanly to savestates
    // and Lab CPU once Takeover triggers.
    static void onPadsReplay(u32 phase, gfPadStatus* pads)
    {
        if (phase == iface::kPadsGame)
        {
            // Set again every match frame, in case anything clears bit 6 while the match runs.
            banHomeMenu(true);
        }
        if (game::codeMenuOpen())
        {
            if (phase == iface::kPadsGame)
            {
                game::trackerStepRuns(false);
            }
            return;
        }
        game::MatchState m = game::matchState();
        game::replayStepPads(phase, pads, m);
        if (phase == iface::kPadsGame)
        {
            display::step(m, game::replayModalOpen());
        }
        if (game::replayModalOpen())
        {
            return;
        }
        if (game::replayActive())
        {
            savestate::onPads(phase, pads);
        }
        if (phase == iface::kPadsGame)
        {
            onPadsReadOnly(phase, pads);
        }
    }

    static void onFighterPadReplay(u32 port, gfPadStatus* pad)
    {
        if (pad == NULL || port >= iface::kPadCount)
        {
            return;
        }
        display::inputFighterPad(port, pad);
        game::replayStepPads(0x1000u | port, pad, game::matchState());
    }

    static void onFighterInputReplay(const iface::FighterInput* call)
    {
        game::replayOnFighterInput(call);
        if (!game::replayActive())
        {
            return;
        }
        if (s_cpuInput != NULL)
        {
            s_cpuInput(call);
        }
        savestate::onFighterInput(call);
    }

    static void onFighterFixCamera(void* fighter)
    {
        extraOverlaysFixCamera(fighter);
    }

    static bool attach(iface::Interface* iface)
    {
        game::initMem2End();
        if (iface->version != iface::kVersion || iface->size != sizeof(iface::Interface))
        {
            return false;
        }
        u8* block = iface->services.settings();
        if (block == NULL)
        {
            return false;
        }
        s_iface = iface;
#ifdef __MWERKS__
        DCFlushRange(replay::bridgeIn(block), sizeof(replay::ExternalReplayBridge));
#endif
        bool isReplay = game::sequenceIs("sqReplay")
                        || (game::sequenceIs("sqVsMelee") && replay::bridgeOfflinePlaybackArmed(block)
                            && !replay::bridgeSdBrepArmed(block));
        s_sessionMode = isReplay ? kSessionReplay : (game::trainingGameMode() ? kSessionTraining : kSessionVsReadOnly);
        s_vsPrevRan = false;
        if (s_sessionMode != kSessionTraining)
        {
            releaseTrainingItemPreload();
        }
#ifdef __MWERKS__
        {
            u32 slabHint = 48u * 1024u;
            if (s_sessionMode == kSessionVsReadOnly)
            {
                slabHint = 16u * 1024u;
            }
            else if (s_sessionMode == kSessionTraining || s_sessionMode == kSessionReplay)
            {
                game::HeapUsage su;
                const u32 kStockNeed = game::kStockPackReserve + game::kPoolBlockHeader + 24u * 1024u;
                bool stockOk = game::code_probe::resolve50ccStockHandle() != 0u
                               && game::heapUsage(0x3Du, su) && su.largest >= kStockNeed
                               && strcmp(game::heapName(0x3Du), "StockResource") == 0;
                if (!stockOk)
                {
                    slabHint = 72u * 1024u;
                }
            }
            game::setMainSlabHint(slabHint);
        }
#endif
#ifdef TM_PERF
        perf::attach();
        perf::announce("main", perf::kMainNames, perf::kMainSections);
#endif
        bindSettings(block);
        if (s_sessionMode == kSessionReplay)
        {
#ifdef __MWERKS__
            ui::pages::pagesAttach();
            cpu::actionsAttach();
#endif
            loadSettings(block);
            storage::attach(block);
            game::replayAttach(true);
            banHomeMenu(true);
            lab::attach(true);
            savestate::attach(true);
            cpu::moduleAttach(iface);
            s_cpuInput = iface->callbacks.fighterInput;
            iface->callbacks.render = onRender;
            iface->callbacks.pads = onPadsReplay;
            iface->callbacks.fighterPad = onFighterPadReplay;
            iface->callbacks.fighterInput = onFighterInputReplay;
            iface->callbacks.fighterFixCamera = NULL;
            return true;
        }
        if (s_sessionMode == kSessionVsReadOnly)
        {
            const Settings& s = settings();
            if (s.magic != kSettingsMagic || s.version != kSettingsVersion || s.size != sizeof(Settings))
            {
#ifdef __MWERKS__
                ui::pages::pagesAttach();
#endif
                loadSettings(block);
                storage::attach(block);
                storage::detach();
                storage::noticeClear();
#ifdef __MWERKS__
                ui::pages::pagesDetach();
#endif
            }
            sanitizeSettings(settings());
            lab::attach();
            iface->callbacks.render = onRender;
            iface->callbacks.pads = onPadsReadOnly;
            iface->callbacks.fighterPad = NULL;
            iface->callbacks.fighterInput = NULL;
            iface->callbacks.fighterFixCamera = NULL;
            TM_LOG("main: read-only offline Versus displays attached\n");
            return true;
        }
#ifdef __MWERKS__
        ui::pages::pagesAttach();
        cpu::actionsAttach();
#endif
        bool reset = loadSettings(block);
        TM_LOG("main: attached in %s / %s; settings v%d at %08x %s\n", game::sceneName(), game::sequenceName(),
               kSettingsVersion, block, reset ? "set to defaults" : "kept");
        // Mark that a Training match ran so returning to Training CSS reopens
        // the boot launcher (while backing out of Stage Select does not).
        drills::Session* ds = drills::sessionIn(block);
        if (ds != NULL)
        {
            ds->matchRan = 1;
        }
        // The SD card's settings (first match of the session), before the
        // features read them.
        storage::attach(block);
        lab::attach();
        savestate::attach();
        iface->callbacks.render = onRender;
        iface->callbacks.pads = onPads;
        iface->callbacks.fighterPad = lab::onFighterPad;
        iface->callbacks.fighterFixCamera = onFighterFixCamera;
        cpu::moduleAttach(iface);
        // The CPU driver fills the fighter-input callback; the savestates see
        // each input after it.
        s_cpuInput = iface->callbacks.fighterInput;
        iface->callbacks.fighterInput = onFighterInput;
        // Recording wraps both: it takes and reads each fighter's input
        // around the CPU driver and the taunt strip, and handles the pads
        // after the savestate (loop top) and the lab (record.h).
        record::attach(iface);
        s_recordPads = iface->callbacks.pads;
        iface->callbacks.pads = onPadsOuter;
        return true;
    }

    static void detach()
    {
        game::endFighterCache();
        if (s_sessionMode == kSessionReplay)
        {
            game::brepRemoveAllHooks();
            game::replayDetach();
            banHomeMenu(false);
            storage::detach();
            savestate::detach();
            cpu::moduleDetach();
            lab::detach();
            ui::labMenuDetach();
#ifdef __MWERKS__
            cpu::actionsDetach();
            ui::pages::pagesDetach();
#endif
            TM_LOG("main: detaching\n");
#ifdef TM_PERF
            perf::detach();
#endif
            s_sessionMode = kSessionTraining;
            s_vsPrevRan = false;
            s_cpuInput = NULL;
            s_iface = NULL;
            return;
        }
        if (s_sessionMode == kSessionVsReadOnly)
        {
            lab::detach();
            TM_LOG("main: detaching\n");
#ifdef TM_PERF
            perf::detach();
#endif
            s_sessionMode = kSessionTraining;
            s_vsPrevRan = false;
            s_iface = NULL;
            return;
        }
        storage::detach();
        savestate::detach();
        record::detach();
        cpu::moduleDetach();
        lab::detach();
        ui::labMenuDetach();
#ifdef __MWERKS__
        cpu::actionsDetach();
        ui::pages::pagesDetach();
#endif
        game::trainingControllerRestore();
        TM_LOG("main: detaching\n");
#ifdef TM_PERF
        perf::detach();
#endif
        s_recordPads = NULL;
        s_iface = NULL;
    }

    const iface::ModuleInfo kModule = {
        iface::kModuleMagic,
        iface::kVersion,
        iface::kKindMatch,
        TM_VERSION,
        attach,
        detach
    };
}
}
