// Mid-session Fighter Swap runtime (gmPlayerInitData + stLoaderPlayer +
// set_guard). Heavy roster data and swap execution live in extra so match
// stays lean.
#define TM_FIGHTER_SWAP_IMPL 1
#include "extra/fighter_swap.h"

#include <cstdio>
#include <ft/ft_manager.h>
#include <gm/gm_global.h>
#include <so/posture/so_posture_module_impl.h>
#include <sr/sr_common.h>
#include <string.h>

#include "extra/drill_practice_driver.h"
#include "extra/extra2_bridge.h"
#include "extra/fighter_swap_core.h"
#include "extra/menu_descriptions.h"
#include "extra/mini_css_core.h"
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "extra/ui_assets.h"
#include "main/cpu/driver.h"
#include "main/cpu/options.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/game/pad_inmatch.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/record/record.h"
#include "main/savestate/savestate.h"
#include "shared/game/code_probe.h"
#include "main/services.h"
#include "main/storage/notice.h"
#include "main/ui/menu.h"
#include "main/ui/pages/fighter_swap.h"
#include "main/ui/pages/pages.h"
#include "main/ui/pages/scenarios.h"
#include "main/ui/style.h"
#include "shared/drill_session.h"
#include "shared/game/frame.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/menu_sound.h"
#include "shared/game/pad_bits.h"
#include "shared/log.h"
#include "shared/telemetry.h"
#include "shared/version.h"

namespace tm {
namespace extra {
    namespace {
        enum {
#if TM_TEST_TELEMETRY
            kDebugMagic = 0x544D4653, // "TMFS"
#endif
            // gmGlobalModeMelee + 0x98: four 0x5C-byte gmPlayerInitData structs.
            kModePlayers = 0x98,
            // gmSelCharData: +0x7 hasChoice, +0x8 icon words, +0xB8 players,
            // +0x43AD8 P+ AltZ/AltR word per port (AltCostume.asm:72-82).
            kSelHasChoice = 0x07,
            kSelIcons = 0x08,
            kSelPlayers = 0xB8,
            kSelAltCostume = 0x43AD8,
            kPlayerSize = 0x5C,
            kPlayerKind = 0x00,
            kPlayerState = 0x01,
            kPlayerColorFile = 0x05,
            kPlayerColor = 0x06,
            kStateHuman = 0,
            kStateCpu = 1,
            // main.dol muMenu costume helpers (RSBE01 rev 2, P+ 3.2.1):
            // 0x800AF8D0 getNumCharColor(int selch),
            // 0x800AF93C getFighterColorFileNo(int selch, int costumeIdx),
            // 0x80585B00 P+ extended CSS/costume table (16 bytes per selch).
            kGetNumColorAddr = addrs::pplus::kAltCostumeCheck,
            kGetColorFileAddr = addrs::pplus::kAltCostumeLoad,
            kCharColorTableAddr = addrs::pplus::kCssCostumeTable,
            kCharColorEntrySize = 16,
            kCharColorMaxIndex = 56,
            // sora_melee AltCostume.asm marker at 0x8084CF38 (b +0x1C; "AltR\0AltZ").
            kAltCostumeMarkerAddr = addrs::pplus::kFighterCostumeLoader,
            kSwapSettleFrames = 2,
            kSwapTimeoutFrames = 600
        };

        enum RefusalCode {
            kRefuseNone = 0,
            kRefuseDrill = 1,
            kRefuseState = 2,
            kRefuseLoading = 3,
            kRefuseSetBudget = 4,
            kRefuseNoChange = 5,
            kRefuseCastFilter = 6
        };

        static FighterSwapAllowFn s_castFilter = NULL;

        const u32 kGetNumColorWords[4] = {0x3C808058u, 0x546025B6u, 0x38845B00u, 0x38600000u};
        const u32 kGetColorFileWords[4] = {0x3CA08058u, 0x54632036u, 0x38A55B00u, 0x5480083Cu};
        const u32 kAltCostumeWords[4] = {0x4800001Cu, 0x416C7452u, 0x00416C74u, 0x5A000000u};

        typedef int (*GetNumColorFn)(int selch);
        typedef int (*GetColorFileFn)(int selch, int costumeIdx);

        struct PendingSlot {
            bool active;
            bool hadSel;
            bool hasPrePos;
            int oldEntryId;
            float preX;
            float preY;
            float preLr;
            u8 wantKind;
            u8 wantColorFile;
            u8 oldKind;
            u8 oldColorFile;
            u8 oldColor;
            u8 oldSelKind;
            u8 oldSelColorFile;
            u8 oldSelColor;
            u32 oldSelIconWord;
        };

#if TM_TEST_TELEMETRY
        // Compact RAM-inspectable telemetry block for live Dolphin tests ("TMFS").
        struct FighterSwapDebugBlock {
            u32 magic;            // +0x00 "TMFS"
            u32 scratchAddr;      // +0x04 FighterSwapMenuState in ui::menuScratch()
            u32 swapCount;        // +0x08 total swaps initiated
            u32 completedCount;   // +0x0C total swaps settled
            u32 refusalCount;     // +0x10 total swaps refused
            u8 inProgress;        // +0x14 1 while stLoaderPlayer transition is active
            u8 lastRefusal;       // +0x15 RefusalCode
            u8 costumeHelperOk;   // +0x16 1 if muMenu costume helpers verified
            u8 altCostumeOk;      // +0x17 1 if AltCostume.asm marker verified
            s8 p1Slot;            // +0x18 active human player index (0..3, -1 if none)
            s8 cpuSlot;           // +0x19 active CPU player index (0..3, -1 if none)
            u8 p1MaxCostume;      // +0x1A current max costume index for P1 selection
            u8 cpuMaxCostume;     // +0x1B current max costume index for CPU selection
            u8 lastP1Kind;        // +0x1C last written P1 gmCharacterKind
            u8 lastP1ColorFile;   // +0x1D last written P1 m_colorFileNo
            u8 lastCpuKind;       // +0x1E last written CPU gmCharacterKind
            u8 lastCpuColorFile;  // +0x1F last written CPU m_colorFileNo
        };
        TM_STATIC_ASSERT(sizeof(FighterSwapDebugBlock) == 0x20, tm_fighter_swap_debug_block_size);
#endif

        struct FighterSwapNet {
            FighterSwapEntry roster[kFighterSwapCount];
            const char* rosterNames[kFighterSwapCount];
            PendingSlot pending[game::kMaxFighters];
#if TM_TEST_TELEMETRY
            FighterSwapDebugBlock debug;
#endif
            ui::pages::ScenarioMenuState savedScenarioMenu;
            ui::pages::ScenarioExtMenuState savedScenarioExt;
            u32 settleFrames;
            u32 waitFrames;
            u32 lastGameFrame;
            u8 prevSelection[2];
            u8 syncedCostume[2];
            u8 userEdited[2];
            u8 gridSavedEdited;
            u8 maxCostume[2];
            u8 gridRepeat[4];
            bool costumeHelperOk;
            bool altCostumeOk;
            bool synced;
            bool swapInProgress;
            bool hadActiveScenario;
            bool p1Swapped;
            s8 p1Slot;
        };

        FighterSwapNet* s_net = NULL;

        bool codeMatches(u32 addr, const u32* words, int count)
        {
            const u32* p = reinterpret_cast<const u32*>(addr);
            for (int i = 0; i < count; i++)
            {
                if (p[i] != words[i])
                {
                    return false;
                }
            }
            return true;
        }

        bool drillActive()
        {
            const drills::Session* s = drills::sessionIn(main::services().settings());
            return s != NULL && s->drill != drills::kDrillNone;
        }

        void setSwapAllowMask(u8 mask)
        {
            drills::Session* s = drills::sessionIn(main::services().settings());
            if (s != NULL)
            {
                s->swapAllowMask = mask;
            }
        }

        void clearSwapAllowPort(int port)
        {
            drills::Session* s = drills::sessionIn(main::services().settings());
            if (s != NULL && port >= 0 && port < game::kMaxFighters)
            {
                s->swapAllowMask &= static_cast<u8>(~(1u << port));
            }
        }

        u8* modePlayers()
        {
            GameGlobal* g = g_GameGlobal;
            if (!game::isRam(g) || !game::isRam(g->m_modeMelee))
            {
                return NULL;
            }
            return reinterpret_cast<u8*>(g->m_modeMelee) + kModePlayers;
        }

        u8* selCharData()
        {
            GameGlobal* g = g_GameGlobal;
            if (!game::isRam(g) || !game::isRam(g->m_selCharData))
            {
                return NULL;
            }
            return reinterpret_cast<u8*>(g->m_selCharData);
        }

        bool selchTableValid(int cssIcon)
        {
            if (s_net == NULL || !s_net->costumeHelperOk || cssIcon < 0 || cssIcon > kCharColorMaxIndex)
            {
                return false;
            }
            const void* entry = reinterpret_cast<const void*>(
                kCharColorTableAddr + static_cast<u32>(cssIcon) * kCharColorEntrySize);
            u32 ptr = game::wordAt(entry, 8);
            return game::isRam(reinterpret_cast<const void*>(ptr));
        }

        int queryNumColors(u8 cssIcon)
        {
            if (!selchTableValid(cssIcon))
            {
                return 1;
            }
            int n = reinterpret_cast<GetNumColorFn>(kGetNumColorAddr)(cssIcon);
            if (n <= 0)
            {
                return 1;
            }
            if (n > kFighterSwapMaxCostume + 1)
            {
                n = kFighterSwapMaxCostume + 1;
            }
            return n;
        }

        u8 queryColorFileNo(u8 cssIcon, int costumeIdx)
        {
            if (!selchTableValid(cssIcon))
            {
                return 0;
            }
            int n = queryNumColors(cssIcon);
            int idx = fighterSwapClampCostume(costumeIdx, n);
            int fileNo = reinterpret_cast<GetColorFileFn>(kGetColorFileAddr)(cssIcon, idx);
            return (fileNo >= 0 && fileNo <= 255) ? static_cast<u8>(fileNo) : 0;
        }

        int detectLiveCostumeIndex(u8 cssIcon, u8 colorFileNo, u8 colorNo)
        {
            if (!selchTableValid(cssIcon))
            {
                return 0;
            }
            int n = queryNumColors(cssIcon);
            u8 files[kFighterSwapMaxCostume + 1];
            for (int i = 0; i < n; i++)
            {
                files[i] = queryColorFileNo(cssIcon, i);
            }
            return fighterSwapFindCostumeIndex(colorFileNo, colorNo, files, n);
        }

        // Finds the first active human and first active CPU player slots by
        // looping over all kMaxFighters entries in m_playersInitData.
        void findTargetSlots(const u8* players, int& p1Slot, int& cpuSlot)
        {
            p1Slot = -1;
            cpuSlot = -1;
            if (players == NULL)
            {
                return;
            }
            for (int p = 0; p < game::kMaxFighters; p++)
            {
                u8 st = players[p * kPlayerSize + kPlayerState];
                if (st == kStateHuman && p1Slot < 0)
                {
                    p1Slot = p;
                }
                else if (st == kStateCpu && cpuSlot < 0)
                {
                    cpuSlot = p;
                }
            }
        }

        int liveEntryId(int playerNo)
        {
            ftManager* mgr = g_ftManager;
            if (!game::isRam(mgr) || playerNo < 0 || playerNo >= game::kMaxFighters)
            {
                return -1;
            }
            int id = mgr->getEntryId(playerNo);
            return mgr->isValidEntryId(id) ? id : -1;
        }

        void updateSideCostumeBound(int side, u8 rosterIdx, u8& costumeVal, bool resetOnFighterChange)
        {
            const FighterSwapEntry* entry = fighterSwapAt(rosterIdx);
            int n = entry != NULL ? queryNumColors(entry->cssIcon) : 1;
            int maxIdx = n > 0 ? n - 1 : 0;
            main::setFighterSwapCostumeMax(side, maxIdx);
            FighterSwapNet* const net = s_net;
            if (net == NULL)
            {
                return;
            }
            net->maxCostume[side == 0 ? 0 : 1] = static_cast<u8>(maxIdx);
#if TM_TEST_TELEMETRY
            if (side == 0)
            {
                net->debug.p1MaxCostume = static_cast<u8>(maxIdx);
            }
            else
            {
                net->debug.cpuMaxCostume = static_cast<u8>(maxIdx);
            }
#endif
            if (resetOnFighterChange && net->prevSelection[side] != 0xFF && net->prevSelection[side] != rosterIdx)
            {
                costumeVal = 0;
            }
            else
            {
                costumeVal = static_cast<u8>(fighterSwapClampCostume(costumeVal, n));
            }
            net->prevSelection[side] = rosterIdx;
        }

        void syncMenuToLive()
        {
            if (s_net == NULL)
            {
                return;
            }
            FighterSwapNet& net = *s_net;
            u8* players = modePlayers();
            int p1Slot = -1;
            int cpuSlot = -1;
            findTargetSlots(players, p1Slot, cpuSlot);
#if TM_TEST_TELEMETRY
            net.debug.p1Slot = static_cast<s8>(p1Slot);
            net.debug.cpuSlot = static_cast<s8>(cpuSlot);
#endif
            ui::pages::FighterSwapMenuState* st = ui::pages::fighterSwapMenuState();
            int slots[2] = {p1Slot, cpuSlot};
            u8* fighters[2] = {&st->p1Fighter, &st->cpuFighter};
            u8* costumes[2] = {&st->p1Costume, &st->cpuCostume};
            for (int side = 0; side < 2; side++)
            {
                int slot = slots[side];
                if (players == NULL || slot < 0)
                {
                    *fighters[side] = 0;
                    *costumes[side] = 0;
                    net.prevSelection[side] = 0;
                    net.syncedCostume[side] = 0;
                    net.userEdited[side] = 0;
                    updateSideCostumeBound(side, 0, *costumes[side], false);
                    continue;
                }
                const u8* pd = players + slot * kPlayerSize;
                int idx = fighterSwapIndexOfKind(pd[kPlayerKind]);
                if (idx < 0)
                {
                    idx = 0;
                }
                *fighters[side] = static_cast<u8>(idx);
                const FighterSwapEntry* entry = fighterSwapAt(idx);
                int cosIdx = entry != NULL
                                 ? detectLiveCostumeIndex(entry->cssIcon, pd[kPlayerColorFile], pd[kPlayerColor])
                                 : 0;
                *costumes[side] = static_cast<u8>(cosIdx);
                net.prevSelection[side] = static_cast<u8>(idx);
                net.syncedCostume[side] = static_cast<u8>(cosIdx);
                net.userEdited[side] = 0;
                updateSideCostumeBound(side, static_cast<u8>(idx), *costumes[side], false);
            }
            net.synced = true;
            st->gridOpen = 0;
        }

        const char* refuseNoticeText(u8 code)
        {
            switch (code)
            {
            case kRefuseDrill:
                return "Fighter Swap unavailable during a Skill Drill";
            case kRefuseSetBudget:
                return "Fighter Swap refused: max 3 fighter sets in match";
            case kRefuseLoading:
                return "Fighter Swap busy: another load is in progress";
            case kRefuseCastFilter:
                return "Fighter Swap refused: fighter unavailable in this drill";
            default:
                return "Fighter Swap unavailable in this match state";
            }
        }

        void recordRefusal(u8 code, const char* why)
        {
#if TM_TEST_TELEMETRY
            if (s_net != NULL)
            {
                s_net->debug.refusalCount++;
                s_net->debug.lastRefusal = code;
            }
#endif
            TM_LOG("swap: refused: %s\n", why);
            storage::notice(storage::kNoticeError, "%s", refuseNoticeText(code));
            ui::menuSound(game::kSoundError);
        }

        bool canSwapNow()
        {
            game::MatchState m = game::matchState();
            const drills::Session* ds = drills::sessionIn(main::services().settings());
            const bool charDrill = (ds != NULL && ds->drill == drills::kDrillCharTraining);
            return s_net != NULL && m.running && m.training
#ifdef __MWERKS__
                   && (!drillActive() || charDrill || extra2BreakTargetsActive() || extra2DrillHudActiveId() != 0)
#else
                   && (!drillActive() || charDrill || breakTargetsActive() || drillHudActiveId() != 0)
#endif
                   && !s_net->swapInProgress && !savestate::loadingFiles();
        }
#ifndef TM_MODULE_EXTRA
        static const char kRosterNames[] =
            "Bowser\0Captain Falcon\0Charizard\0Dedede\0Diddy Kong\0Donkey Kong\0Falco\0Fox\0Ganondorf\0"
            "Giga Bowser\0Ice Climbers\0Ike\0Ivysaur\0Jigglypuff\0Kirby\0Knuckles\0Link\0Lucario\0Lucas\0"
            "Luigi\0Mario\0Marth\0Meta Knight\0Mewtwo\0Mr. Game & Watch\0Ness\0Olimar\0Peach\0Pikachu\0Pit\0"
            "R.O.B.\0Roy\0Samus\0Sheik\0Snake\0Sonic\0Sopo\0Squirtle\0Toon Link\0Wario\0Wario-Man\0Wolf\0"
            "Yoshi\0Zelda\0Zero Suit Samus\0";
#endif
        static const u8 kRosterKinds[kFighterSwapCount] = {
            0x0C, 0x0A, 0x1E, 0x23, 0x1C, 0x01, 0x15, 0x07, 0x16, 0x2C, 0x10, 0x25, 0x22, 0x27, 0x06,
            0x35, 0x02, 0x24, 0x1B, 0x09, 0x00, 0x13, 0x18, 0x33, 0x14, 0x0B, 0x1A, 0x0D, 0x08, 0x19,
            0x26, 0x32, 0x03, 0x0F, 0x2A, 0x2B, 0x11, 0x20, 0x28, 0x17, 0x2D, 0x29, 0x05, 0x0E, 0x04
        };
        static const u8 kRosterIcons[kFighterSwapCount] = {
            0x0C, 0x0A, 0x2A, 0x1F, 0x1A, 0x01, 0x13, 0x07, 0x14, 0x0C, 0x10, 0x21, 0x2C, 0x23, 0x06,
            0x30, 0x02, 0x20, 0x19, 0x09, 0x00, 0x11, 0x16, 0x2E, 0x12, 0x0B, 0x18, 0x0D, 0x08, 0x17,
            0x22, 0x2D, 0x03, 0x0F, 0x26, 0x27, 0x10, 0x2B, 0x24, 0x15, 0x15, 0x25, 0x05, 0x0E, 0x04
        };

        void initRoster(FighterSwapNet& net)
        {
#ifndef TM_MODULE_EXTRA
            const char* p = kRosterNames;
#endif
            for (int i = 0; i < kFighterSwapCount; i++)
            {
#ifdef TM_MODULE_EXTRA
                const char* name = extraString(kExtraStrRosterNames, static_cast<u8>(i));
#else
                const char* name = p;
                while (*p++ != '\0') {}
#endif
                u8 k = kRosterKinds[i];
                net.roster[i].name = name;
                net.roster[i].gmKind = k;
                net.roster[i].cssIcon = kRosterIcons[i];
                net.roster[i].setGroup = fighterSwapSetGroup(k);
                net.rosterNames[i] = name;
            }
        }
    }

#ifdef __MWERKS__
    const FighterSwapEntry* fighterSwapRoster()
    {
        return s_net != NULL ? s_net->roster : NULL;
    }
#endif

    void fighterSwapAttach()
    {
        s_castFilter = NULL;
        setSwapAllowMask(0u);
        freeNetPtr(s_net);
        s_net = allocNetArray<FighterSwapNet>(1);
        memset(ui::pages::fighterSwapMenuState(), 0, sizeof(ui::pages::FighterSwapMenuState));
        main::setFighterSwapCostumeMax(0, 0);
        main::setFighterSwapCostumeMax(1, 0);
        if (s_net == NULL)
        {
            main::setFighterSwapLabels(NULL, 0);
            return;
        }
        FighterSwapNet& net = *s_net;
        net.costumeHelperOk = codeMatches(kGetNumColorAddr, kGetNumColorWords, 4)
                              && codeMatches(kGetColorFileAddr, kGetColorFileWords, 4);
        u32 altMarker = game::code_probe::relAddr(addrs::rel::kModSoraMelee, addrs::rel::kSoraMeleeText,
                                                  kAltCostumeMarkerAddr);
        net.altCostumeOk = game::code_probe::matchWords(altMarker, kAltCostumeWords, 4u);
        net.prevSelection[0] = 0xFF;
        net.prevSelection[1] = 0xFF;
        initRoster(net);
#if TM_TEST_TELEMETRY
        net.debug.magic = kDebugMagic;
        net.debug.scratchAddr = reinterpret_cast<u32>(ui::pages::fighterSwapMenuState());
        net.debug.costumeHelperOk = net.costumeHelperOk ? 1 : 0;
        net.debug.altCostumeOk = net.altCostumeOk ? 1 : 0;
        net.debug.p1Slot = -1;
        net.debug.cpuSlot = -1;
#endif
        main::setFighterSwapLabels(net.rosterNames, kFighterSwapCount - 1);
#if TM_TEST_TELEMETRY
        TM_LOG("swap: debug block %08x; costumes %s, alt %s\n", &net.debug, net.costumeHelperOk ? "ok" : "fallback",
               net.altCostumeOk ? "ok" : "off");
#else
        TM_LOG("swap: costumes %s, alt %s\n", net.costumeHelperOk ? "ok" : "fallback",
               net.altCostumeOk ? "ok" : "off");
#endif
    }

    void fighterSwapDetach()
    {
        s_castFilter = NULL;
        setSwapAllowMask(0u);
        main::setFighterSwapLabels(NULL, 0);
        main::setFighterSwapCostumeMax(0, 0);
        main::setFighterSwapCostumeMax(1, 0);
        freeNetPtr(s_net);
    }

    void fighterSwapTick(const game::MatchState& match)
    {
        if (s_net == NULL)
        {
            return;
        }
        FighterSwapNet& net = *s_net;
        if (!lab::menuOpen())
        {
            net.synced = false;
        }
        if (!net.swapInProgress)
        {
#if TM_TEST_TELEMETRY
            net.debug.inProgress = 0;
#endif
            return;
        }
#if TM_TEST_TELEMETRY
        net.debug.inProgress = 1;
#endif
        if (!match.running || !match.training)
        {
            net.swapInProgress = false;
            net.p1Swapped = false;
            net.hadActiveScenario = false;
            memset(net.pending, 0, sizeof(net.pending));
            setSwapAllowMask(0u);
#if TM_TEST_TELEMETRY
            net.debug.inProgress = 0;
#endif
            return;
        }
        // Only advance swap completion tracking on simulated unpaused frames.
        if (match.paused || lab::menuOpen())
        {
            return;
        }
        u32 curFrame = game::frameCounter();
        if (curFrame == net.lastGameFrame)
        {
            return;
        }
        net.lastGameFrame = curFrame;
        net.waitFrames++;

        bool allReady = !savestate::loadingFiles();
        if (allReady)
        {
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            for (int p = 0; p < game::kMaxFighters; p++)
            {
                if (!net.pending[p].active)
                {
                    continue;
                }
                bool foundNew = false;
                for (int i = 0; i < n; i++)
                {
                    if (refs[i].playerNo == p && refs[i].entryId >= 0 && refs[i].entryId != net.pending[p].oldEntryId
                        && game::fighterModules(refs[i].fighter) != NULL)
                    {
                        foundNew = true;
                        break;
                    }
                }
                if (!foundNew)
                {
                    allReady = false;
                    break;
                }
                clearSwapAllowPort(p);
            }
        }

        if (allReady)
        {
            if (++net.settleFrames >= kSwapSettleFrames)
            {
                net.swapInProgress = false;
                setSwapAllowMask(0u);
#if TM_TEST_TELEMETRY
                net.debug.inProgress = 0;
                net.debug.completedCount++;
#endif
                PendingSlot donePending[game::kMaxFighters];
                memcpy(donePending, net.pending, sizeof(donePending));
                memset(net.pending, 0, sizeof(net.pending));
                TM_LOG("swap: complete after %u frames\n", net.waitFrames);
                bool hadScenario = net.hadActiveScenario;
                if (net.hadActiveScenario)
                {
                    net.hadActiveScenario = false;
#ifdef __MWERKS__
                    extra2SwapOp(kE2RestoreSwap, &net.savedScenarioMenu, &net.savedScenarioExt);
#else
                    scenarioPresetsRestoreAfterSwap(net.savedScenarioMenu, net.savedScenarioExt);
#endif
                }
#ifdef __MWERKS__
                bool didP1 = net.p1Swapped;
                net.p1Swapped = false;
                extra2SwapOp(kE2PostSwapDone, didP1 ? &net : NULL, NULL);
                bool generalLabSwap = !hadScenario && !drillActive() && !extra2BreakTargetsActive()
                                      && extra2DrillHudActiveId() == 0;
#else
                if (net.p1Swapped)
                {
                    net.p1Swapped = false;
                    drillHudOnFighterSwap();
                    breakTargetsOnFighterSwap();
                }
                if (drillHudActiveId() != 0)
                {
                    drillPracticeReset();
                }
                bool generalLabSwap = !hadScenario && !drillActive() && !breakTargetsActive()
                                      && drillHudActiveId() == 0;
#endif
                if (generalLabSwap)
                {
                    game::FighterRef refs[game::kMaxFighters];
                    int n = game::listFighters(refs, game::kMaxFighters);
                    for (int i = 0; i < n; i++)
                    {
                        int p = refs[i].playerNo;
                        if (p >= 0 && p < game::kMaxFighters && donePending[p].active && donePending[p].hasPrePos)
                        {
                            warpGroundClean(refs[i], donePending[p].preX, donePending[p].preY, game::damage(refs[i]),
                                            donePending[p].preLr, true, -1, true);
                        }
                    }
                }
            }
        }
        else
        {
            net.settleFrames = 0;
            if (net.waitFrames >= kSwapTimeoutFrames)
            {
                net.swapInProgress = false;
                setSwapAllowMask(0u);
#if TM_TEST_TELEMETRY
                net.debug.inProgress = 0;
#endif
                // Keep gmPlayerInitData and gmSelCharData synced on a rare timeout.
                u8* players = modePlayers();
                u8* sel = selCharData();
                bool p1Completed = false;
                for (int p = 0; p < game::kMaxFighters; p++)
                {
                    const PendingSlot& ps = net.pending[p];
                    if (!ps.active)
                    {
                        continue;
                    }
                    s32 curId = liveEntryId(p);
                    if (curId >= 0 && curId != ps.oldEntryId)
                    {
                        if (p == static_cast<int>(net.p1Slot)) p1Completed = true;
                        continue;
                    }
                    if (players != NULL)
                    {
                        u8* pd = players + p * kPlayerSize;
                        pd[kPlayerKind] = ps.oldKind;
                        pd[kPlayerColorFile] = ps.oldColorFile;
                        pd[kPlayerColor] = ps.oldColor;
                    }
                    if (sel != NULL && ps.hadSel)
                    {
                        u8* sp = sel + kSelPlayers + p * kPlayerSize;
                        sp[kPlayerKind] = ps.oldSelKind;
                        sp[kPlayerColorFile] = ps.oldSelColorFile;
                        sp[kPlayerColor] = ps.oldSelColor;
                        *reinterpret_cast<u32*>(sel + kSelIcons + 4 * p) = ps.oldSelIconWord;
                    }
                }
                if (net.hadActiveScenario)
                {
                    net.hadActiveScenario = false;
#ifdef __MWERKS__
                    extra2SwapOp(kE2RestoreSwap, &net.savedScenarioMenu, &net.savedScenarioExt);
#else
                    scenarioPresetsRestoreAfterSwap(net.savedScenarioMenu, net.savedScenarioExt);
#endif
                }
                bool didP1 = net.p1Swapped && p1Completed;
                net.p1Swapped = false;
#ifdef __MWERKS__
                if (didP1)
                {
                    extra2SwapOp(kE2PostSwapDone, &net, NULL);
                }
#else
                if (didP1)
                {
                    drillHudOnFighterSwap();
                    breakTargetsOnFighterSwap();
                }
                if (didP1 && drillHudActiveId() != 0)
                {
                    drillPracticeReset();
                }
#endif
                memset(net.pending, 0, sizeof(net.pending));
                TM_LOG("swap: wait timed out after %u frames\n", net.waitFrames);
            }
        }
    }

    bool fighterSwapRow()
    {
        if (!canSwapNow())
        {
            return false;
        }
        if (!s_net->synced)
        {
            syncMenuToLive();
        }
        return true;
    }

    void fighterSwapChanged()
    {
        if (s_net == NULL || !s_net->synced)
        {
            return;
        }
        ui::pages::FighterSwapMenuState* st = ui::pages::fighterSwapMenuState();
        if (s_castFilter != NULL)
        {
            u8* picks[2] = {&st->p1Fighter, &st->cpuFighter};
            for (int side = 0; side < 2; side++)
            {
                u8 cur = *picks[side];
                const FighterSwapEntry* e = fighterSwapAt(cur);
                if (e != NULL && !fighterSwapTargetAllowed(s_castFilter, side, e->gmKind))
                {
                    int prev = s_net->prevSelection[side] < kFighterSwapCount ? s_net->prevSelection[side] : 0;
                    int diff = static_cast<int>(cur) - prev;
                    int delta = (diff == 1 || diff == -(kFighterSwapCount - 1)) ? 1 : -1;
                    *picks[side] = static_cast<u8>(fighterSwapStepAllowedRosterIndex(s_castFilter, side, prev, delta));
                }
            }
        }
        if (st->p1Fighter != s_net->prevSelection[0] || st->p1Costume != s_net->syncedCostume[0])
        {
            s_net->userEdited[0] = 1;
        }
        if (st->cpuFighter != s_net->prevSelection[1] || st->cpuCostume != s_net->syncedCostume[1])
        {
            s_net->userEdited[1] = 1;
        }
        updateSideCostumeBound(0, st->p1Fighter, st->p1Costume, true);
        updateSideCostumeBound(1, st->cpuFighter, st->cpuCostume, true);
        s_net->syncedCostume[0] = st->p1Costume;
        s_net->syncedCostume[1] = st->cpuCostume;
    }

        static bool executeSwap(FighterSwapNet& net, u8* players, const u8 targetKinds[game::kMaxFighters],
                                const u8 targetCostumes[game::kMaxFighters],
                                const u8 targetColorFiles[game::kMaxFighters],
                                const u8 targetIcons[game::kMaxFighters], const bool active[game::kMaxFighters],
                                const bool wantChange[game::kMaxFighters], int p1Slot, int cpuSlot, bool cpuChanged,
                                u8 newCpuKind, bool closeMenu)
        {
#if TM_TEST_TELEMETRY
            FighterSwapDebugBlock& s_debug = net.debug;
#endif
            PendingSlot* s_pending = net.pending;
            if (s_castFilter != NULL)
            {
                for (int p = 0; p < game::kMaxFighters; p++)
                {
                    int logicalSide = (p == p1Slot) ? 0 : 1;
                    if (active[p] && wantChange[p] && !fighterSwapTargetAllowed(s_castFilter, logicalSide, targetKinds[p]))
                    {
                        recordRefusal(kRefuseCastFilter, "fighter disallowed by active mode cast filter");
                        return false;
                    }
                }
            }

            // Enforce <= 3 distinct fighter sets only when extra resides in OverlayFighter4.
            bool extraHoldsSet3 = false;
            game::HeapUsage of4;
            if (game::heapUsage(Heaps::OverlayFighter4, of4))
            {
                u32 selfAddr = reinterpret_cast<u32>(&fighterSwapApply);
                extraHoldsSet3 = (selfAddr >= of4.start && selfAddr < of4.end);
            }
            if (!fighterSwapFitsBudget(targetKinds, active, game::kMaxFighters, extraHoldsSet3))
            {
                recordRefusal(kRefuseSetBudget, "would require 4th fighter set while extra holds OverlayFighter4");
                return false;
            }

            // ---- 1. Pre-swap cleanup barrier across all subsystems ----
            const ui::pages::ScenarioMenuState* curScen = ui::pages::scenarioMenuState();
            const ui::pages::ScenarioExtMenuState* curExt = ui::pages::scenarioExtMenuState();
            net.hadActiveScenario = curScen->preset != ui::pages::kPresetOff;
            if (net.hadActiveScenario)
            {
                net.savedScenarioMenu = *curScen;
                net.savedScenarioExt = *curExt;
            }
#ifdef __MWERKS__
            extra2SwapOp(kE2PrepareSwap, NULL, NULL);
            record::prepareSwap();
            savestate::resetForSwap();
            cpu::optionsPrepareSwap(cpuChanged, cpuChanged ? fighterSwapCounterFtKind(newCpuKind) : -1);
            lab::prepareSwap();
#else
            scenarioPresetsPrepareSwap();
            drillHudPrepareSwap();
            breakTargetsPrepareSwap();
            record::prepareSwap();
            savestate::resetForSwap();
            cpu::optionsPrepareSwap(cpuChanged, cpuChanged ? fighterSwapCounterFtKind(newCpuKind) : -1);
            lab::prepareSwap();
            extraFrameSnapshotReset();
            frameMeterReset();
            diReset();
            comboLabReset();
            coreDrillEnginesSavestateReset();
            floatPsResetTransient();
            pplusTechReset();
            heatmapReset();
            adaptiveCpuReset();
            frameDataReset();
            for (int slot = 0; slot < cpu::kMaxSlots; slot++)
            {
                pplusRecoveryReset(slot);
            }
            characterLabPrepareSwap();
#endif

            // ---- 2. Write gmPlayerInitData / gmSelCharData for every changed player ----
            memset(net.pending, 0, sizeof(net.pending));
            game::FighterRef preRefs[game::kMaxFighters];
            int preCount = game::listFighters(preRefs, game::kMaxFighters);
            for (int i = 0; i < preCount; i++)
            {
                int p = preRefs[i].playerNo;
                if (p < 0 || p >= game::kMaxFighters || !wantChange[p])
                {
                    continue;
                }
                const soModuleEnumeration* pm = game::fighterModules(preRefs[i].fighter);
                if (pm != NULL && game::isRam(pm->m_postureModule)
                    && !game::outOfPlay(game::fighterStatus(pm), false))
                {
                    Vec3f curPos = pm->m_postureModule->getPos();
                    s_pending[p].hasPrePos = true;
                    s_pending[p].preX = curPos.m_x;
                    s_pending[p].preY = curPos.m_y;
                    s_pending[p].preLr = fighterFacing(pm);
                }
            }
            u8 allowMask = 0u;
            for (int p = 0; p < game::kMaxFighters; p++)
            {
                if (wantChange[p])
                {
                    allowMask |= static_cast<u8>(1u << p);
                }
            }
            setSwapAllowMask(allowMask);
            u8* sel = selCharData();
            for (int p = 0; p < game::kMaxFighters; p++)
            {
                if (!wantChange[p])
                {
                    continue;
                }
                u8* pd = players + p * kPlayerSize;
                u8 oldKind = pd[kPlayerKind];
                s_pending[p].active = true;
                s_pending[p].oldEntryId = liveEntryId(p);
                s_pending[p].wantKind = targetKinds[p];
                s_pending[p].wantColorFile = targetColorFiles[p];
                s_pending[p].oldKind = oldKind;
                s_pending[p].oldColorFile = pd[kPlayerColorFile];
                s_pending[p].oldColor = pd[kPlayerColor];

                pd[kPlayerKind] = targetKinds[p];
                pd[kPlayerColorFile] = targetColorFiles[p];
                pd[kPlayerColor] = targetCostumes[p];

                if (sel != NULL)
                {
                    u8* sp = sel + kSelPlayers + p * kPlayerSize;
                    s_pending[p].hadSel = true;
                    s_pending[p].oldSelKind = sp[kPlayerKind];
                    s_pending[p].oldSelColorFile = sp[kPlayerColorFile];
                    s_pending[p].oldSelColor = sp[kPlayerColor];
                    s_pending[p].oldSelIconWord = *reinterpret_cast<u32*>(sel + kSelIcons + 4 * p);
                    // Clear P+ AltZ/AltR word so AltCostume.asm does not overwrite
                    // m_colorFileNo to 61/62 on the next frame. If AltCostume.asm
                    // was modified on a custom build, still clear value-matched
                    // "AltR"/"AltZ"/"AltL" tags safely.
                    {
                        u32* altWord = reinterpret_cast<u32*>(sel + kSelAltCostume + p * kPlayerSize);
                        if (game::isRam(altWord))
                        {
                            u32 curAlt = *altWord;
                            if (net.altCostumeOk || curAlt == 0x416C7452u || curAlt == 0x416C745Au
                                || curAlt == 0x416C744Cu)
                            {
                                *altWord = 0;
                            }
                        }
                    }
                    // Keep gmSelCharData (+0xB8 players & +0x8 CSS icon words) in
                    // sync for recording exports and returning to CSS. Match
                    // muSelCharTask::setToGlobal (0x806846E0): +0x05 holds the
                    // CSS costume slot index (NOT the Fit*.pac file ID) so
                    // scSelCharacter::initPlayerArea (0x80685BE8) does not
                    // double-map non-contiguous P+ costumes out of bounds.
                    sp[kPlayerKind] = targetKinds[p];
                    sp[kPlayerColorFile] = targetCostumes[p];
                    sp[kPlayerColor] = targetCostumes[p];
                    *reinterpret_cast<u32*>(sel + kSelIcons + 4 * p) = static_cast<u32>(targetIcons[p]) << 8;
                    sel[kSelHasChoice] = 1;
                }

#if TM_TEST_TELEMETRY
                if (p == p1Slot)
                {
                    s_debug.lastP1Kind = targetKinds[p];
                    s_debug.lastP1ColorFile = targetColorFiles[p];
                }
                else if (p == cpuSlot)
                {
                    s_debug.lastCpuKind = targetKinds[p];
                    s_debug.lastCpuColorFile = targetColorFiles[p];
                }
#endif

                TM_LOG("swap: P%d kind %u->%u costume %u (file %u, icon 0x%02x)\n", p + 1, oldKind, targetKinds[p],
                       targetCostumes[p], targetColorFiles[p], targetIcons[p]);
            }

            net.p1Slot = static_cast<s8>(p1Slot);
            net.p1Swapped = (p1Slot >= 0 && wantChange[p1Slot]);
            net.swapInProgress = true;
            net.settleFrames = 0;
            net.waitFrames = 0;
            net.lastGameFrame = game::frameCounter();
            net.synced = false;
#if TM_TEST_TELEMETRY
            s_debug.inProgress = 1;
            s_debug.lastRefusal = kRefuseNone;
            s_debug.swapCount++;
#endif

            if (closeMenu)
            {
                lab::closeMenu();
            }
            return true;
        }

        static u8* prepareSwapArrays(FighterSwapNet& net, u8 targetKinds[game::kMaxFighters],
                                     u8 targetCostumes[game::kMaxFighters], u8 targetColorFiles[game::kMaxFighters],
                                     u8 targetIcons[game::kMaxFighters], bool active[game::kMaxFighters],
                                     bool wantChange[game::kMaxFighters], int& p1Slot, int& cpuSlot)
        {
            const drills::Session* ds = drills::sessionIn(main::services().settings());
            const bool charDrill = (ds != NULL && ds->drill == drills::kDrillCharTraining);
#ifdef __MWERKS__
            if (drillActive() && !charDrill && !extra2BreakTargetsActive() && extra2DrillHudActiveId() == 0)
#else
            if (drillActive() && !charDrill && !breakTargetsActive() && drillHudActiveId() == 0)
#endif
            {
                recordRefusal(kRefuseDrill, "drill active");
                return NULL;
            }
            game::MatchState m = game::matchState();
            if (!m.running || !m.training)
            {
                recordRefusal(kRefuseState, "not in a running Training match");
                return NULL;
            }
            if (net.swapInProgress || savestate::loadingFiles())
            {
                recordRefusal(kRefuseLoading, "swap or file load already in progress");
                return NULL;
            }
            u8* players = modePlayers();
            if (players == NULL)
            {
                recordRefusal(kRefuseState, "match setup unreadable");
                return NULL;
            }
            findTargetSlots(players, p1Slot, cpuSlot);
            for (int p = 0; p < game::kMaxFighters; p++)
            {
                const u8* pd = players + p * kPlayerSize;
                u8 state = pd[kPlayerState];
                active[p] = (state == kStateHuman || state == kStateCpu);
                targetKinds[p] = pd[kPlayerKind];
                targetColorFiles[p] = pd[kPlayerColorFile];
                targetCostumes[p] = pd[kPlayerColor];
                targetIcons[p] = 0;
                wantChange[p] = false;
            }
            return players;
        }

    void fighterSwapApply()
    {
        if (s_net == NULL)
        {
            return;
        }
        FighterSwapNet& net = *s_net;
#if TM_TEST_TELEMETRY
        FighterSwapDebugBlock& s_debug = net.debug;
#endif
        u8 targetKinds[game::kMaxFighters];
        u8 targetCostumes[game::kMaxFighters];
        u8 targetColorFiles[game::kMaxFighters];
        u8 targetIcons[game::kMaxFighters];
        bool active[game::kMaxFighters];
        bool wantChange[game::kMaxFighters];
        int p1Slot = -1;
        int cpuSlot = -1;
        u8* players = prepareSwapArrays(net, targetKinds, targetCostumes, targetColorFiles, targetIcons, active,
                                        wantChange, p1Slot, cpuSlot);
        if (players == NULL)
        {
            return;
        }
#if TM_TEST_TELEMETRY
        s_debug.p1Slot = static_cast<s8>(p1Slot);
        s_debug.cpuSlot = static_cast<s8>(cpuSlot);
#endif
        if (p1Slot < 0 && cpuSlot < 0)
        {
            recordRefusal(kRefuseState, "no active fighters");
            return;
        }

        ui::pages::FighterSwapMenuState* st = ui::pages::fighterSwapMenuState();
        int sideSlots[2] = {p1Slot, cpuSlot};
        u8 sideFighters[2] = {st->p1Fighter, st->cpuFighter};
        u8 sideCostumes[2] = {st->p1Costume, st->cpuCostume};
        bool anyChange = false;
        bool cpuChanged = false;
        u8 newCpuKind = 0;

        for (int side = 0; side < 2; side++)
        {
            if (!net.userEdited[side] && sideFighters[side] == net.prevSelection[side]
                && sideCostumes[side] == net.syncedCostume[side])
            {
                continue;
            }
            if (side == 1 && drillPracticeCpuInStandby())
            {
                continue;
            }
            int p = sideSlots[side];
            if (p < 0 || !active[p])
            {
                continue;
            }
            const FighterSwapEntry* entry = fighterSwapAt(sideFighters[side]);
            if (entry == NULL)
            {
                continue;
            }
            int numColors = queryNumColors(entry->cssIcon);
            u8 cosIdx = static_cast<u8>(fighterSwapClampCostume(sideCostumes[side], numColors));
            u8 colorFile = queryColorFileNo(entry->cssIcon, cosIdx);
            const u8* pd = players + p * kPlayerSize;
            targetKinds[p] = entry->gmKind;
            targetCostumes[p] = cosIdx;
            targetColorFiles[p] = colorFile;
            targetIcons[p] = entry->cssIcon;
            if (entry->gmKind != pd[kPlayerKind] || colorFile != pd[kPlayerColorFile])
            {
                wantChange[p] = true;
                anyChange = true;
                if (side == 1)
                {
                    cpuChanged = true;
                    newCpuKind = entry->gmKind;
                }
            }
        }

        if (!anyChange)
        {
#if TM_TEST_TELEMETRY
            s_debug.lastRefusal = kRefuseNoChange;
#endif
            TM_LOG("swap: no changes selected\n");
            lab::closeMenu();
            return;
        }

        executeSwap(net, players, targetKinds, targetCostumes, targetColorFiles, targetIcons, active, wantChange,
                    p1Slot, cpuSlot, cpuChanged, newCpuKind, true);
    }

    bool fighterSwapRequestCpu(u8 gmKind, bool closeMenu)
    {
        if (s_net == NULL || drillPracticeCpuInStandby())
        {
            return false;
        }
        FighterSwapNet& net = *s_net;
        u8 targetKinds[game::kMaxFighters];
        u8 targetCostumes[game::kMaxFighters];
        u8 targetColorFiles[game::kMaxFighters];
        u8 targetIcons[game::kMaxFighters];
        bool active[game::kMaxFighters];
        bool wantChange[game::kMaxFighters];
        int p1Slot = -1;
        int cpuSlot = -1;
        u8* players = prepareSwapArrays(net, targetKinds, targetCostumes, targetColorFiles, targetIcons, active,
                                        wantChange, p1Slot, cpuSlot);
        if (players == NULL || cpuSlot < 0 || !active[cpuSlot])
        {
            return false;
        }
        const FighterSwapEntry* entry = fighterSwapAt(fighterSwapIndexOfKind(gmKind));
        if (entry == NULL)
        {
            return false;
        }
        if (targetKinds[cpuSlot] == entry->gmKind)
        {
            if (closeMenu) lab::closeMenu();
            return true;
        }
        targetKinds[cpuSlot] = entry->gmKind;
        targetCostumes[cpuSlot] = 0;
        targetColorFiles[cpuSlot] = queryColorFileNo(entry->cssIcon, 0);
        targetIcons[cpuSlot] = entry->cssIcon;
        wantChange[cpuSlot] = true;
        return executeSwap(net, players, targetKinds, targetCostumes, targetColorFiles, targetIcons, active, wantChange,
                           p1Slot, cpuSlot, true, entry->gmKind, closeMenu);
    }

    bool fighterSwapRandomCpu(bool closeMenu)
    {
        if (s_net == NULL || drillPracticeCpuInStandby() || !canSwapNow())
        {
            return false;
        }
        FighterSwapNet& net = *s_net;
        u8 targetKinds[game::kMaxFighters];
        u8 targetCostumes[game::kMaxFighters];
        u8 targetColorFiles[game::kMaxFighters];
        u8 targetIcons[game::kMaxFighters];
        bool active[game::kMaxFighters];
        bool wantChange[game::kMaxFighters];
        int p1Slot = -1;
        int cpuSlot = -1;
        u8* players = prepareSwapArrays(net, targetKinds, targetCostumes, targetColorFiles, targetIcons, active,
                                        wantChange, p1Slot, cpuSlot);
        if (players == NULL || cpuSlot < 0 || !active[cpuSlot])
        {
            return false;
        }
        static u32 s_randCpuRng = 0x52414E44u;
        s_randCpuRng ^= game::frameCounter() * 2654435761u + 0x9E3779B9u;
        int idx = fighterSwapPickRandomCpuIndex(s_castFilter, targetKinds[cpuSlot], s_randCpuRng);
        const FighterSwapEntry* entry = fighterSwapAt(idx);
        if (entry == NULL)
        {
            return false;
        }
        return fighterSwapRequestCpu(entry->gmKind, closeMenu);
    }

    bool fighterSwapBusy()
    {
        return s_net != NULL && s_net->swapInProgress;
    }

    void fighterSwapSetCastFilter(FighterSwapAllowFn filter)
    {
        s_castFilter = filter;
    }

    FighterSwapAllowFn fighterSwapCastFilter()
    {
        return s_castFilter;
    }

    u8 fighterSwapMaxCostume(int side)
    {
        return s_net != NULL ? s_net->maxCostume[side == 0 ? 0 : 1] : 0u;
    }

    bool fighterSwapCellEligible(int side, u8 gmKind)
    {
        return fighterSwapTargetAllowed(s_castFilter, side == 0 ? 0 : 1, gmKind);
    }

    static bool gridRepeatTick(u8& counter, bool held)
    {
        if (!held)
        {
            counter = 0;
            return false;
        }
        if (counter == 0)
        {
            counter = 1;
            return true;
        }
        if (counter < 255)
        {
            counter++;
        }
        int after = static_cast<int>(counter) - ui::style::kRepeatStart;
        return after > 0 && (after % ui::style::kRepeatEvery) == 0;
    }

    static void forceCloseSwapGrid(ui::pages::FighterSwapMenuState* st)
    {
        if (st->gridOpen != 0 && s_net != NULL)
        {
            int side = st->gridOpen == 1 ? 0 : 1;
            if (side == 0)
            {
                st->p1Fighter = st->gridSavedFighter;
                st->p1Costume = st->gridSavedCostume;
            }
            else
            {
                st->cpuFighter = st->gridSavedFighter;
                st->cpuCostume = st->gridSavedCostume;
            }
            s_net->userEdited[side] = s_net->gridSavedEdited;
            fighterSwapChanged();
        }
        st->gridOpen = 0;
        if (s_net != NULL)
        {
            memset(s_net->gridRepeat, 0, sizeof(s_net->gridRepeat));
        }
    }

    u32 fighterSwapGrid(u32 op, const main::MenuPad* pad)
    {
        ui::pages::FighterSwapMenuState* st = ui::pages::fighterSwapMenuState();
        if (st == NULL)
        {
            return 0u;
        }
        if (op == main::kSwapGridForceClose)
        {
            forceCloseSwapGrid(st);
            return 0u;
        }
        if (op == main::kSwapGridRandomCpu)
        {
            forceCloseSwapGrid(st);
            return fighterSwapRandomCpu(true) ? 1u : 0u;
        }
        if (s_net == NULL || !canSwapNow())
        {
            st->gridOpen = 0;
            return 0u;
        }
        if (!s_net->synced)
        {
            syncMenuToLive();
        }
        if (op == main::kSwapGridOpenP1 || op == main::kSwapGridOpenCpu)
        {
            bool isP1 = (op == main::kSwapGridOpenP1);
            if (!isP1 && drillPracticeCpuInStandby())
            {
                return 0u;
            }
            st->gridOpen = isP1 ? 1u : 2u;
            u8 curF = isP1 ? st->p1Fighter : st->cpuFighter;
            u8 curC = isP1 ? st->p1Costume : st->cpuCostume;
            st->gridSavedFighter = curF;
            st->gridSavedCostume = curC;
            s_net->gridSavedEdited = s_net->userEdited[isP1 ? 0 : 1];
            st->gridCursor = miniCssCellForRoster(curF);
            memset(s_net->gridRepeat, 0, sizeof(s_net->gridRepeat));
            ui::menuSound(game::kSoundConfirm);
            return 1u;
        }
        if (op != main::kSwapGridStep || st->gridOpen == 0)
        {
            return 0u;
        }
        if (pad == NULL)
        {
            forceCloseSwapGrid(st);
            return 1u;
        }

        const int kStickDeadZone = 40;
        const bool isP1 = (st->gridOpen == 1);
        const int side = isP1 ? 0 : 1;
        u8& targetF = isP1 ? st->p1Fighter : st->cpuFighter;
        u8& targetC = isP1 ? st->p1Costume : st->cpuCostume;

        bool up = (pad->held & game::kPadDUp) != 0 || pad->stickY > kStickDeadZone;
        bool down = (pad->held & game::kPadDDown) != 0 || pad->stickY < -kStickDeadZone;
        bool left = (pad->held & game::kPadDLeft) != 0 || pad->stickX < -kStickDeadZone;
        bool right = (pad->held & game::kPadDRight) != 0 || pad->stickX > kStickDeadZone;

        int dRow = 0;
        int dCol = 0;
        if (gridRepeatTick(s_net->gridRepeat[0], up && !down))
        {
            dRow = -1;
        }
        else if (gridRepeatTick(s_net->gridRepeat[1], down && !up))
        {
            dRow = 1;
        }
        if (gridRepeatTick(s_net->gridRepeat[2], left && !right))
        {
            dCol = -1;
        }
        else if (gridRepeatTick(s_net->gridRepeat[3], right && !left))
        {
            dCol = 1;
        }

        if (dCol != 0 || dRow != 0)
        {
            u8 nextCell = miniCssMove(st->gridCursor, dCol, dRow);
            if (nextCell != st->gridCursor)
            {
                st->gridCursor = nextCell;
                targetF = static_cast<u8>(miniCssRosterIndex(nextCell));
                s_net->userEdited[side] = 1;
                updateSideCostumeBound(side, targetF, targetC, true);
                s_net->syncedCostume[side] = targetC;
                ui::menuSound(game::kSoundMove);
            }
        }

        // Match native Brawl CSS: X/Y cycles costumes on GCC/Classic (never L/R);
        // Wii Remote uses A and Nunchuk uses C/2.
        if (miniCssCostumeStep(pad->controllerType, pad->pressed, s_net->maxCostume[side], targetC))
        {
            s_net->userEdited[side] = 1;
            s_net->syncedCostume[side] = targetC;
            ui::menuSound(game::kSoundMove);
        }

        if ((pad->pressed & game::kPadA) != 0)
        {
            const FighterSwapEntry* curEntry = fighterSwapAt(targetF);
            if (curEntry != NULL && !fighterSwapCellEligible(side, curEntry->gmKind))
            {
                ui::menuSound(game::kSoundError);
                return 1u;
            }
            st->gridOpen = 0;
            ui::menuSound(game::kSoundConfirm);
            return (isP1 && drillPracticeCpuInStandby()) ? 2u : 1u;
        }
        if ((pad->pressed & game::kPadB) != 0)
        {
            targetF = st->gridSavedFighter;
            targetC = st->gridSavedCostume;
            s_net->userEdited[side] = s_net->gridSavedEdited;
            updateSideCostumeBound(side, targetF, targetC, false);
            s_net->syncedCostume[side] = targetC;
            st->gridOpen = 0;
            ui::menuSound(game::kSoundBack);
            return 1u;
        }
        return 1u;
    }

    namespace {
#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void drawMiniCssGrid(bool railMode, const ui::pages::FighterSwapMenuState& st)
        {
            const MiniCssLayout lo = miniCssLayout(railMode);
            const bool isP1 = (st.gridOpen == 1u);
            const int side = isP1 ? 0 : 1;
            const u8 curCell = st.gridCursor < kMiniCssCount ? st.gridCursor : 0u;
            const u8 targetCostume = isP1 ? st.p1Costume : st.cpuCostume;
            const u8 maxCostume = fighterSwapMaxCostume(side);
            const bool solo = drillPracticeCpuInStandby();
            const int p1Cell = static_cast<int>(miniCssCellForRoster(st.p1Fighter));
            const int cpuCell = solo ? -1 : static_cast<int>(miniCssCellForRoster(st.cpuFighter));

            const float px = ui::style::cx(lo.panelL);
            const float py = lo.panelT;
            const float pw = ui::style::w(lo.panelR - lo.panelL);
            const float ph = lo.panelB - lo.panelT;
            const float bx = ui::style::gw(ui::style::kFibHair);
            const float by = ui::style::kFibHair;

            gfx::fillRect(px - bx, py - by, pw + 2.0f * bx, ph + 2.0f * by, 0x05080DF8u);
            gfx::fillGradV(px, py, pw, ph, 0x131B26F8u, 0x0C111AF8u);
            gfx::fillGradV(px, py, pw, lo.hdrH, 0x1A293AF8u, 0x121D2BF8u);
            gfx::fillRect(px, py, pw, by, 0x2C4056FFu);
            gfx::fillRect(px, py + lo.hdrH - by, pw, by, 0x2C4056FFu);

            const float hdrMid = py + lo.hdrH * 0.5f;
            const float badgeW = ui::style::gw(32.0f);
            const float badgeH = 16.0f;
            const float badgeX = px + ui::style::gw(8.0f);
            const float badgeY = hdrMid - badgeH * 0.5f;
            const gfx::Rgba cursorCol = isP1 ? 0xFFD400FFu : 0xFF424EFFu;
            const gfx::Rgba badgeBot = isP1 ? 0xC89E00FFu : 0xC4202CFFu;
            gfx::fillGradV(badgeX, badgeY, badgeW, badgeH, cursorCol, badgeBot);

            const float cw = ui::style::w(lo.cellW);
            const float ch = lo.cellH;
            const float insetX = ui::style::gw(2.0f);
            const float tabW = ui::style::gw(9.0f);
            const u8* gmKinds = miniCssGmKinds();
            for (int c = 0; c < kMiniCssCount; c++)
            {
                float vx = 0.0f, vy = 0.0f;
                miniCssCellRect(lo, c, vx, vy);
                float cx0 = ui::style::cx(vx);
                const bool focused = (c == static_cast<int>(curCell));
                const bool elig = fighterSwapCellEligible(side, gmKinds[c]);
                gfx::Rgba border = focused ? cursorCol : (elig ? 0x2C3E52FFu : 0x1A222ECCu);
                gfx::Rgba fillTop = focused ? 0x2A394BF4u : (elig ? 0x1A2432ECu : 0x10151EE0u);
                gfx::Rgba fillBot = focused ? 0x1B2635F4u : (elig ? 0x111924ECu : 0x0A0E14E0u);
                gfx::fillRect(cx0, vy, cw, ch, border);
                gfx::fillGradV(cx0 + insetX, vy + 2.0f, cw - 2.0f * insetX, ch - 4.0f, fillTop, fillBot);
                if (focused)
                {
                    gfx::fillRect(cx0 + insetX, vy + 2.0f, cw - 2.0f * insetX, 2.0f,
                                  isP1 ? 0xFFF39AFFu : 0xFF8A92FFu);
                }
                if (c == p1Cell)
                {
                    gfx::fillRect(cx0 + insetX, vy + 2.0f, tabW, 4.0f, 0xFFD400FFu);
                }
                if (c == cpuCell)
                {
                    gfx::fillRect(cx0 + cw - insetX - tabW, vy + 2.0f, tabW, 4.0f, 0xFF424EFFu);
                }
            }

            if (uiAssetsStockBegin())
            {
                const float iw = ui::style::gw(lo.iconSize);
                const float ih = lo.iconSize;
                for (int c = 0; c < kMiniCssCount; c++)
                {
                    u8 cosIdx = (c == static_cast<int>(curCell)) ? targetCostume : 0u;
                    float vx = 0.0f, vy = 0.0f;
                    miniCssCellRect(lo, c, vx, vy);
                    float cx0 = ui::style::cx(vx);
                    u32 tint = fighterSwapCellEligible(side, gmKinds[c]) ? 0xFFFFFFFFu : 0xFFFFFF4Du;
                    uiAssetsDrawStockIcon(2 + c, gmKinds[c], cosIdx, cx0 + (cw - iw) * 0.5f,
                                          vy + (ch - ih) * 0.5f, iw, ih, tint);
                }
                uiAssetsStockEnd();
            }

            float badgeScale = ui::style::scaleForCap(8.5f);
            float badgeTy = ui::style::textYForCap(hdrMid - 8.5f * 0.5f, badgeScale);
            const char* sideLbl = isP1 ? "P1" : "CPU";
            float sideW = gfx::textWidth(sideLbl, badgeScale);
            gfx::text(badgeX + (badgeW - sideW) * 0.5f, badgeTy, sideLbl, isP1 ? 0x10141CFFu : 0xFFFFFFFFu,
                      badgeScale, badgeScale);

            const FighterSwapEntry* curEntry = fighterSwapAt(miniCssRosterIndex(curCell));
            const char* fName = (curEntry != NULL && curEntry->name != NULL) ? curEntry->name : "";
            const bool curElig = curEntry == NULL || fighterSwapCellEligible(side, curEntry->gmKind);
            float nameScale = ui::style::scaleForCap(10.5f);
            float nameTy = ui::style::textYForCap(hdrMid - 10.5f * 0.5f, nameScale);

            char rightBuf[28];
            gfx::Rgba rightCol = maxCostume > 0 ? 0xFFD400FFu : 0xA8B6C8FFu;
            if (!curElig)
            {
                strcpy(rightBuf, "Not eligible in this mode");
                rightCol = 0xFF6B6BFFu;
            }
            else
            {
                snprintf(rightBuf, sizeof(rightBuf), "Costume %u / %u", static_cast<unsigned>(targetCostume + 1u),
                         static_cast<unsigned>(maxCostume + 1u));
            }
            float cosScale = ui::style::scaleForCap(8.5f);
            float cosTy = ui::style::textYForCap(hdrMid - 8.5f * 0.5f, cosScale);
            float cosW = gfx::textWidth(rightBuf, cosScale);
            float cosX = (px + pw) - ui::style::gw(8.0f) - cosW;
            float nameX = badgeX + badgeW + ui::style::gw(8.0f);
            float nameMaxW = cosX - ui::style::gw(8.0f) - nameX;
            float nameW = gfx::textWidth(fName, nameScale);
            float nameSx = (nameMaxW > 4.0f && nameW > nameMaxW && nameW > 0.0f) ? (nameScale * nameMaxW / nameW)
                                                                                 : nameScale;
            gfx::text(nameX, nameTy, fName, curElig ? 0xF4F8FCFFu : 0x8C9AB0FFu, nameSx, nameScale);
            gfx::text(cosX, cosTy, rightBuf, rightCol, cosScale, cosScale);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void drawStockCard(float x, float y, float tw, float th, gfx::Rgba frameTop, gfx::Rgba frameBot)
        {
            float px2 = ui::style::gw(2.0f);
            float px1 = ui::style::gw(1.0f);
            gfx::fillRect(x, y, tw, th, 0x05080DF8u);
            gfx::fillGradV(x + px2, y + 2.0f, tw - 2.0f * px2, th - 4.0f, frameTop, frameBot);
            gfx::fillRect(x + 2.0f * px2, y + 4.0f, tw - 4.0f * px2, th - 8.0f, 0x05080DF0u);
            gfx::fillGradV(x + 2.0f * px2 + px1, y + 5.0f, tw - 4.0f * px2 - 2.0f * px1, th - 10.0f,
                           0x364456F8u, 0x243040F8u);
        }
    }

    void fighterSwapDrawPageOverlay(u8 pageId, bool railMode)
    {
        if (pageId != ui::pages::P_FIGHTER_SWAP)
        {
            return;
        }
        const ui::pages::FighterSwapMenuState* st = ui::pages::fighterSwapMenuState();
        if (st == NULL)
        {
            return;
        }
        if (st->gridOpen != 0)
        {
            drawMiniCssGrid(railMode, *st);
            return;
        }
        const FighterSwapEntry* entries[2] = {fighterSwapAt(st->p1Fighter), fighterSwapAt(st->cpuFighter)};
        if (entries[0] == NULL || entries[1] == NULL)
        {
            return;
        }

        const bool solo = drillPracticeCpuInStandby();
        const int sides = solo ? 1 : 2;
        float paneCenter = railMode ? 392.0f : 315.0f;
        float topY = solo ? 214.0f : 292.0f;
        float tileW = 54.0f;
        float tileH = 54.0f;
        float gap = 36.0f;
        float tw = ui::style::gw(tileW);
        float gapPx = ui::style::gw(gap);
        float midX = ui::style::cx(paneCenter);

        float cardX[2] = {
            solo ? (midX - tw * 0.5f) : (midX - gapPx * 0.5f - tw),
            midX + gapPx * 0.5f
        };

        static const gfx::Rgba kFrameTop[2] = {0xF25860FFu, 0x5AB2FCFFu};
        static const gfx::Rgba kFrameBot[2] = {0xB2242CFFu, 0x2470C4FFu};
        for (int s = 0; s < sides; s++)
        {
            drawStockCard(cardX[s], topY, tw, tileH, kFrameTop[s], kFrameBot[s]);
        }

        if (!solo)
        {
            float midY = topY + tileH * 0.5f;
            const float vsCap = 11.5f;
            float vsSc = ui::style::displayScaleForCap(vsCap);
            float vsW = gfx::displayTextWidth("VS", vsSc);
            float vsY = ui::style::displayYForCap(midY - vsCap * 0.5f, vsSc);
            gfx::displayText(midX - vsW * 0.5f, vsY, "VS", 0xE6F0F8FFu, 0x8FA4B8FFu, vsSc, vsSc, 1.25f, 0x05080DF0u);
        }

        const u8 cosIdx[2] = {st->p1Costume, st->cpuCostume};
        if (!uiAssetsStockBegin())
        {
            return;
        }
        float iconW = ui::style::gw(32.0f);
        float iconH = 32.0f;
        float iconY = topY + (tileH - iconH) * 0.5f;
        for (int s = 0; s < sides; s++)
        {
            uiAssetsDrawStockIcon(s, entries[s]->gmKind, cosIdx[s], cardX[s] + (tw - iconW) * 0.5f,
                                  iconY, iconW, iconH, 0xFFFFFFFFu);
        }
        uiAssetsStockEnd();
    }
}
}
