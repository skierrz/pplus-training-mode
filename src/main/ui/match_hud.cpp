#include "main/ui/match_hud.h"

#ifdef __MWERKS__
#include <gf/gf_heap_manager.h>
#endif

#include "main/services.h"
#include "main/ui/pages/scenarios.h"
#include "shared/drill_session.h"
#include "shared/game/mem.h"
#include "shared/log.h"

// The centre HUD is IfMngr+0x44 (0x800DBFE0), made for every match by
// 0x800DD528 / 0x800DD6E4 from heap 40. RSBE01 rev 2 as Project+ 3.2.1 runs it.
namespace tm {
namespace ui {

    enum {
        kIfMngr = 0x805A02D0,
        kMngrKind = 0x4,     // 5 in a Training match (0x800DB944: info_training)
        kMngrResFile = 0x1C, // nw4r::g3d::ResFile for info_training.pac file 30 (0x800DBB38)
        kMngrCentre = 0x44,
        kMngrPlayers = 0x4C, // IfPlayer* [4] (0x809625D4-0x809625EC)
        kMngrPlayerSlots = 0x68, // u8 slot[4] mapping playerNo -> IfPlayer index
        kIfPlayerParts = 0x28,   // MuObject* [50] (0x800E1408-0x800E1440)
        kIfPlayerPartCount = 50,
        kIfPlayerGroups = 0xF0,  // ScnGroup* [3] roots (0x800E13D8-0x800E1404)
        kIfPlayerGroupCount = 3,
        kScnObjFlags = 0xCC,     // OPTID_DISABLE_GATHER bit 0x10 (0x801AAE64)
        kScnObjDisableGather = 0x10,
        kKindTraining = 5,
        kFlags = 0x0,
        kState = 0x4,        // IfCenter state: 0=idle, 1=Ready, 2=Count, 3=GO! (0x800DE360)
        kTimerOn = 0x80,     // set time returns at once without it (0x800DDD24-30)
        kNoCountdown = 0x40, // without it, 300 frames or less shows the countdown (0x800DDD34-64)
        kGroup = 0x8,        // the HUD's scene group; the timer prefers +0xC's (0x800DDD78-AC)
        kTimerGroup = 0xC,
        kMtitleObj = 0x40,   // MuObject* InfMtitle_TopN (0x800DE698)
        kReadyObj = 0x44,    // MuObject* InfReady_TopN (0x800DE64C)
        kGoObj = 0x48,       // MuObject* InfGo_TopN (0x800DE8E4)
        kKumiteSlot75 = 0x13C, // MuObject* InfKumite0000_TopN (316(centre), 0x800DD85C)
        kMuObjScnMdl = 0x10, // ScnMdl* inside MuObject (0x800DE66C)
        kTimerMdl = 0x154,   // made for every match (0x800DD738-54)
        kKumiteMdl = 0x160,  // ScnMdl* for InfKumite top-left counter (352(centre), 0x800DD874)
        kGoFollows = 0x16C,  // u8 flag: transition from Ready -> GO! (0x800DE760)
        kMdlParent = 0x4,    // non-zero while in a group (0x800DDD6C, 0x800DE20C)
        kGroupRemove = 0x3C, // the group's vtable: take a model out (0x800DDD8C, 0x800DF510)
        kKumiteTable = 0x80408658,      // 2-entry model table: InfKumite0000/0001_TopN
        kCentreLoadModels = 0x800DD960, // (centre, table, count, resFileObj)
        kScnMdlConstruct = 0x801B4AF4,  // (allocator, 0, 4, resMdl)
        kTimerSetup = 0x800DDB54, // (centre); allocates nothing
        kSetTime = 0x800DDCF8,    // (centre, frames)
        kSetKumite = 0x800DF4AC   // (centre, count)
    };

    typedef void (*CentreFn)(void* centre);
    typedef void (*CentreValueFn)(void* centre, s32 value);
    typedef void (*CentreLoadFn)(void* centre, const void* table, s32 count, void* resFileObj);
    typedef void* (*ScnMdlConstructFn)(void* alloc, u32 zero, u32 unk4, void* resMdl);
    typedef void (*RemoveFn)(void* group, void* model);

    // Asked for since the last render call.
    static bool s_wantTimer = false;
    static s32 s_frames = 0;
    static bool s_wantCounter = false;
    static s32 s_counterCount = 0;
    static s32 s_lastCounterCount = -1;
    static bool s_kumiteUnavailable = false;
    static u8 s_wantHideMask = 0;
    static u8 s_hiddenMask = 0;

    // The centre as first seen in this match. Savestates restore its flags
    // but not this module's data, so who owns the timer is decided once, from
    // the flags before we touch them.
    static u8* s_centre = NULL;
    static u8 s_firstFlags = 0;
    static bool s_loggedReadySuppress = false;

    static u8* trainingManager()
    {
        u8* manager = *reinterpret_cast<u8**>(kIfMngr);
        if (!game::isRam(manager) || game::wordAt(manager, kMngrKind) != kKindTraining)
        {
            return NULL;
        }
        return manager;
    }

    static u8* trainingCentre()
    {
        u8* manager = trainingManager();
        if (manager == NULL)
        {
            return NULL;
        }
        u8* centre = reinterpret_cast<u8*>(game::wordAt(manager, kMngrCentre));
        return game::isRam(centre) ? centre : NULL;
    }

    static void setScnObjGatherHidden(u8* scnObj, bool hide)
    {
        if (!game::isRam(scnObj))
        {
            return;
        }
        u32* flags = reinterpret_cast<u32*>(scnObj + kScnObjFlags);
        if (hide)
        {
            *flags |= kScnObjDisableGather;
        }
        else
        {
            *flags &= ~static_cast<u32>(kScnObjDisableGather);
        }
    }

    static void applyPlayerDamageHudHidden(u8* manager, int playerNo, bool hide)
    {
        if (!game::isRam(manager) || playerNo < 0 || playerNo >= 4)
        {
            return;
        }
        u8 slot = game::byteAt(manager, kMngrPlayerSlots + static_cast<u32>(playerNo));
        if (slot >= 4u)
        {
            return;
        }
        u8* ifPlayer = reinterpret_cast<u8*>(game::wordAt(manager, kMngrPlayers + static_cast<u32>(slot) * 4u));
        if (!game::isRam(ifPlayer))
        {
            return;
        }
        for (int i = 0; i < kIfPlayerPartCount; i++)
        {
            u8* part = reinterpret_cast<u8*>(game::wordAt(ifPlayer, kIfPlayerParts + static_cast<u32>(i) * 4u));
            if (game::isRam(part))
            {
                u8* scn = reinterpret_cast<u8*>(game::wordAt(part, kMuObjScnMdl));
                setScnObjGatherHidden(scn, hide);
            }
        }
        for (int g = 0; g < kIfPlayerGroupCount; g++)
        {
            u8* grp = reinterpret_cast<u8*>(game::wordAt(ifPlayer, kIfPlayerGroups + static_cast<u32>(g) * 4u));
            setScnObjGatherHidden(grp, hide);
        }
    }

    static bool removeModelPtr(u8* centre, u32 groupAt, void* mdl)
    {
        void* group = reinterpret_cast<void*>(game::wordAt(centre, groupAt));
        if (!game::isRam(group) || !game::isRam(mdl) || game::wordAt(mdl, kMdlParent) == 0)
        {
            return false;
        }
        u32 vtable = game::wordAt(group, 0);
        reinterpret_cast<RemoveFn>(game::wordAt(reinterpret_cast<void*>(vtable), kGroupRemove))(group, mdl);
        return true;
    }

    static void removeFrom(u8* centre, u32 groupAt, u32 mdlAt)
    {
        void* mdl = reinterpret_cast<void*>(game::wordAt(centre, mdlAt));
        removeModelPtr(centre, groupAt, mdl);
    }

    static bool removeMuObject(u8* centre, u32 objAt)
    {
        void* muObj = reinterpret_cast<void*>(game::wordAt(centre, objAt));
        if (!game::isRam(muObj))
        {
            return false;
        }
        void* mdl = reinterpret_cast<void*>(game::wordAt(muObj, kMuObjScnMdl));
        return removeModelPtr(centre, kGroup, mdl);
    }

    static bool shouldSuppressReadyGo()
    {
        const drills::Session* ds = drills::sessionIn(main::services().settings());
        if (ds != NULL)
        {
            // Focused Tech Practice drills & challenges (1..15). Leave normal
            // Training Lab (0) and Break the Targets! (17) countdown intact.
            if (ds->drill >= drills::kDrillLedgedash && ds->drill <= drills::kDrillSnakeRecovery)
            {
                return true;
            }
            if ((ds->pendingScenario & 0x7Fu) != 0u)
            {
                return true;
            }
        }
        const pages::ScenarioMenuState* sm = pages::scenarioMenuState();
        return sm != NULL && sm->preset != 0u;
    }

    static void suppressReadyGo(u8* centre)
    {
        u32* statePtr = reinterpret_cast<u32*>(centre + kState);
        u32 st = *statePtr;
        bool removed = false;
        removed |= removeMuObject(centre, kMtitleObj);
        removed |= removeMuObject(centre, kReadyObj);
        removed |= removeMuObject(centre, kGoObj);
        if (st == 1u || st == 3u)
        {
            centre[kGoFollows] = 0;
            *statePtr = 0u;
            removed = true;
        }
        if (removed && !s_loggedReadySuppress)
        {
            s_loggedReadySuppress = true;
            TM_LOG("match hud: suppressed Ready/GO banner for drill/scenario\n");
        }
    }

    static void applyTimer(u8* centre)
    {
        // A match with its own timer keeps it (never so in Training so far).
        if (s_firstFlags & kTimerOn)
        {
            return;
        }
        bool on = (centre[kFlags] & kTimerOn) != 0;
        if (s_wantTimer)
        {
            if (!on)
            {
                centre[kFlags] |= kTimerOn | kNoCountdown;
                reinterpret_cast<CentreFn>(kTimerSetup)(centre);
                TM_LOG("match hud: timer shown (centre %08x flags %02x)\n", centre, centre[kFlags]);
            }
            centre[kFlags] |= kNoCountdown;
            reinterpret_cast<CentreValueFn>(kSetTime)(centre, s_frames < 0 ? 0 : s_frames);
        }
        else if (on)
        {
            centre[kFlags] = static_cast<u8>((centre[kFlags] & ~(kTimerOn | kNoCountdown))
                                             | (s_firstFlags & kNoCountdown));
            // as set time does when it shows the countdown instead
            removeFrom(centre, game::wordAt(centre, kTimerGroup) != 0 ? kTimerGroup : kGroup, kTimerMdl);
            TM_LOG("match hud: timer hidden\n");
        }
    }

#ifdef __MWERKS__
    // Bounds-checked NW4R BRRES ResDic scan (guarding against custom
    // info_training.pac missing InfKumite models, since 0x800DD960 dereferences
    // MuObject::create unchecked). Accepts signed negative/positive ResDic
    // offsets without UB and bounds every string read to `fileSize`.
    static u32 findBrresDictEntry(const u8* base, u32 fileSize, u32 dictOff, const char* name, u32 maxEntries)
    {
        if (dictOff >= fileSize || fileSize - dictOff < 0x18u)
        {
            return 0u;
        }
        const u8* dict = base + dictOff;
        u32 num = game::wordAt(dict, 4u);
        if (num == 0u || num > maxEntries || 8u + (num + 1u) * 16u > fileSize - dictOff)
        {
            return 0u;
        }
        for (u32 i = 1u; i <= num; i++)
        {
            u32 off = 8u + i * 16u;
            s32 strRel = static_cast<s32>(game::wordAt(dict, off + 8u));
            s32 datRel = static_cast<s32>(game::wordAt(dict, off + 12u));
            if (strRel == 0 || datRel == 0)
            {
                continue;
            }
            if (strRel < 0 ? (0u - static_cast<u32>(strRel)) >= dictOff : static_cast<u32>(strRel) >= fileSize - dictOff)
            {
                continue;
            }
            if (datRel < 0 ? (0u - static_cast<u32>(datRel)) >= dictOff : static_cast<u32>(datRel) >= fileSize - dictOff)
            {
                continue;
            }
            u32 strOff = dictOff + static_cast<u32>(strRel);
            const char* entryName = reinterpret_cast<const char*>(base + strOff);
            u32 rem = fileSize - strOff;
            u32 j = 0u;
            while (j < rem && entryName[j] == name[j])
            {
                if (name[j] == '\0')
                {
                    return dictOff + static_cast<u32>(datRel);
                }
                j++;
            }
        }
        return 0u;
    }

    static bool resFileHasKumiteModels(u8* manager)
    {
        const u8* base = reinterpret_cast<const u8*>(game::wordAt(manager, kMngrResFile));
        if (!game::isRam(base) || !game::isRam(base + 0x2Fu) || game::wordAt(base, 0u) != 0x62726573u) // "bres"
        {
            return false;
        }
        u32 fileSize = game::wordAt(base, 0x08u);
        u32 hdrSize = game::wordAt(base, 0x0Cu) >> 16;
        if (fileSize < 0x30u || fileSize > 16u * 1024u * 1024u || !game::isRam(base + fileSize - 1u)
            || hdrSize < 16u || hdrSize > fileSize - 0x20u || game::wordAt(base, hdrSize) != 0x726F6F74u) // "root"
        {
            return false;
        }
        u32 modelsOff = findBrresDictEntry(base, fileSize, hdrSize + 8u, "3DModels(NW4R)", 32u);
        return modelsOff != 0u
               && findBrresDictEntry(base, fileSize, modelsOff, "InfKumite0000_TopN", 256u) != 0u
               && findBrresDictEntry(base, fileSize, modelsOff, "InfKumite0001_TopN", 256u) != 0u;
    }

    // Mirrors IfCenter::init (0x800DD848-874) once per Training match. Heap 40
    // holds ~468 KiB free; IfCenter::~IfCenter (0x800DE290) frees slots 0..80
    // and centre+0x154..+0x160 automatically on match exit.
    static bool ensureKumiteCounter(u8* manager, u8* centre)
    {
        if (game::isRam(reinterpret_cast<void*>(game::wordAt(centre, kKumiteMdl))))
        {
            return true;
        }
        if (s_kumiteUnavailable || game::wordAt(centre, kKumiteSlot75) != 0u)
        {
            return false;
        }
        if (!resFileHasKumiteModels(manager))
        {
            s_kumiteUnavailable = true;
            TM_LOG("match hud: InfKumite models missing in info_training.pac; combo counter unavailable\n");
            return false;
        }
        void* resFileObj = manager + kMngrResFile;
        reinterpret_cast<CentreLoadFn>(kCentreLoadModels)(
            centre, reinterpret_cast<const void*>(kKumiteTable), 2, resFileObj);
        u8* slot75 = reinterpret_cast<u8*>(game::wordAt(centre, kKumiteSlot75));
        if (!game::isRam(slot75))
        {
            s_kumiteUnavailable = true;
            return false;
        }
        void* resMdl = reinterpret_cast<void*>(game::wordAt(slot75, kMuObjScnMdl));
        MEMAllocator* alloc40 = gfHeapManager::getMEMAllocator(static_cast<Heaps::HeapType>(40));
        if (!game::isRam(resMdl) || !game::isRam(alloc40))
        {
            s_kumiteUnavailable = true;
            return false;
        }
        void* scnMdl = reinterpret_cast<ScnMdlConstructFn>(kScnMdlConstruct)(alloc40, 0u, 4u, resMdl);
        if (!game::isRam(scnMdl))
        {
            s_kumiteUnavailable = true;
            return false;
        }
        *reinterpret_cast<void**>(centre + kKumiteMdl) = scnMdl;
        s_lastCounterCount = -1;
        TM_LOG("match hud: InfKumite counter created (centre %08x mdl %08x)\n", centre, scnMdl);
        return true;
    }

    static void applyComboCounter(u8* manager, u8* centre)
    {
        if (s_wantCounter)
        {
            if (!ensureKumiteCounter(manager, centre))
            {
                return;
            }
            s32 val = s_counterCount < 0 ? 0 : (s_counterCount > 9999 ? 9999 : s_counterCount);
            void* mdl = reinterpret_cast<void*>(game::wordAt(centre, kKumiteMdl));
            bool attached = game::isRam(mdl) && game::wordAt(mdl, kMdlParent) != 0u;
            if (!attached || val != s_lastCounterCount)
            {
                reinterpret_cast<CentreValueFn>(kSetKumite)(centre, val);
                s_lastCounterCount = val;
            }
        }
        else
        {
            void* mdl = reinterpret_cast<void*>(game::wordAt(centre, kKumiteMdl));
            if (game::isRam(mdl) && game::wordAt(mdl, kMdlParent) != 0u)
            {
                removeFrom(centre, kGroup, kKumiteMdl);
            }
            s_lastCounterCount = -1;
        }
    }
#endif

    void showMatchTimer(s32 frames)
    {
        s_wantTimer = true;
        s_frames = frames;
    }

    void showComboCounter(s32 count)
    {
        s_wantCounter = true;
        s_counterCount = count;
    }

    void matchHudResetCounterCache()
    {
        s_lastCounterCount = -1;
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void hidePlayerDamageHud(int playerNo)
    {
        if (playerNo >= 0 && playerNo < 4)
        {
            s_wantHideMask = static_cast<u8>(s_wantHideMask | (1u << playerNo));
        }
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    void matchHudApply(const game::MatchState& m)
    {
        u8* manager = trainingManager();
        u8* anyCentre = trainingCentre();
        static u8* s_seenCentre = NULL;
        if (anyCentre != s_seenCentre)
        {
            s_seenCentre = anyCentre;
            s_lastCounterCount = -1;
            s_kumiteUnavailable = false;
#ifdef __MWERKS__
            s_loggedReadySuppress = false;
#endif
        }
#ifdef __MWERKS__
        if (anyCentre != NULL && shouldSuppressReadyGo())
        {
            suppressReadyGo(anyCentre);
        }
#endif
        u8* centre = m.running ? anyCentre : NULL;
        // Latch the game's timer flags once the match actually runs (after countdown/setup),
        // matching pre-ReadyGo-suppression behaviour so game-owned timers are never misread.
        if (centre != NULL && centre != s_centre)
        {
            s_centre = centre;
            s_firstFlags = game::byteAt(centre, kFlags);
            s_lastCounterCount = -1;
            s_kumiteUnavailable = false;
            TM_LOG("match hud: centre %08x, flags %02x%s\n", centre, s_firstFlags,
                   (s_firstFlags & kTimerOn) ? ": the game's own timer is on, left alone" : "");
        }
#ifdef __MWERKS__
        if (centre != NULL)
        {
            applyTimer(centre);
            if (manager != NULL)
            {
                applyComboCounter(manager, centre);
            }
        }
#else
        (void)m;
#endif
        if (manager != NULL)
        {
            u8 activeMask = static_cast<u8>(s_wantHideMask | s_hiddenMask);
            for (int p = 0; p < 4; p++)
            {
                u8 bit = static_cast<u8>(1u << p);
                if ((activeMask & bit) != 0u)
                {
                    // Re-apply every frame while requested so Brawl animations/respawns
                    // never flash P2's 0% back, and clear immediately once unrequested.
                    applyPlayerDamageHudHidden(manager, p, (s_wantHideMask & bit) != 0u);
                }
            }
            s_hiddenMask = s_wantHideMask;
        }
        else
        {
            s_hiddenMask = 0;
        }
        s_wantTimer = false;
        s_wantCounter = false;
        s_wantHideMask = 0;
    }
}
}
