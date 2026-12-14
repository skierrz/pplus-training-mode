#include "main/storage/recording_file.h"

#include <OS/OSTime.h>
#include <cstdio>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <gm/gm_global.h>
#include <memory.h>
#include <stddef.h>

#include "main/cpu/lab_data.h"
#include "main/game/match.h"
#include "main/lab.h"
#include "main/record/record.h"
#include "main/record/recording_fsm.h"
#include "main/record/slots.h"
#include "main/settings.h"
#include "main/storage/areas.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/storage/notice.h"
#include "main/ui/lab_menu.h"
#include "shared/game/code_probe.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/log.h"

// OSTicksToCalendarTime: RSBE01 rev 2 symbol 0x801E1D80 (link/EXTRA.lst).
namespace tm {
namespace storage {
    using main::Settings;

    enum {
        // Built and read in one block of the Network heap, which a Training
        // match leaves free except for the costume decompression buffer (up to
        // 0x10BA20 bytes, leaving ~0x37D40) while a fighter's files load, and
        // the extra module's resident working buffers (~30 KiB). Requiring
        // kTempReserve (512 KiB) past `bytes` waits out costume decompression
        // while coexisting cleanly with extra's Network buffers.
        kTempHeap = Heaps::Network,
        kTempMax = 0x30000,
        kTempReserve = 0x80000,
        kWaitMs = 5000,
        // gmGlobalModeMelee (gm_global_mode_melee.h: the stage kind at
        // m_meleeInitData +0x12, P+ m_isHazardOff at m_meleeInitData +0x21
        // bit 0x20 per P+ Random.asm:1024-1031, the gmPlayerInitData array
        // at +0x98) and gmSelCharData (gm_sel_char_data.h; its icon words at
        // +0x8 are described in menu/game/training.cpp).
        kModeStage = 0x1A,
        kModeHazardFlags = 0x29,
        kModeHazardOffBit = 0x20,
        kModePlayers = 0x98,
        kPlayerSize = 0x5C,
        kPlayerKind = 0x0,
        kPlayerState = 0x1,
        kPlayerColorFile = 0x5,
        kPlayerColor = 0x6,
        kSelIcons = 0x8,
        kSelPlayers = 0xB8,
        kPorts = 4
    };
    static const u32 kRecordingAreas = (1u << kAreaRecording) | (1u << kAreaCpu) | (1u << kAreaCpuTables);

    enum Phase { kIdle, kExportFolder, kExportWrite, kImportWait, kImportRead };
    // Rendered frames an import has waited for its two buffers (the game
    // can hold load-time data in both heaps as the match starts; not
    // checked in the game's code).
    enum { kImportWaitFrames = 900 };
    static int s_phase = kIdle;
    static Job s_job;
    static bool s_jobStale = false; // timed-out request still draining
    static u8* s_buffer = NULL;
    static u32 s_size = 0;
    static char s_name[kNameMax];
    static int s_waited = 0;
    static bool s_importAllocatedStorage = false;

    // Pre-import Lab settings snapshot (allocated lazily in Heaps::Network on
    // first .tmr import so imported .tmr settings never overwrite SD saves or
    // leak into future matches).
    struct ImportSettingsSnap {
        main::RecordingSettings recording;
        main::CpuSettings cpu;
        cpu::CpuTables cpuTables;
    };
    static ImportSettingsSnap* s_importSnap = NULL;
#ifndef __MWERKS__
    static ImportSettingsSnap s_importSnapHost;
#endif

    static void captureImportSnap(const Settings& s)
    {
        if (s_importSnap != NULL)
        {
            return;
        }
#ifdef __MWERKS__
        s_importSnap = static_cast<ImportSettingsSnap*>(
            game::allocNetworkZero(static_cast<u32>(sizeof(ImportSettingsSnap))));
#else
        s_importSnap = &s_importSnapHost;
        memset(s_importSnap, 0, sizeof(ImportSettingsSnap));
#endif
        if (s_importSnap != NULL)
        {
            s_importSnap->recording = s.recording;
            s_importSnap->cpu = s.cpu;
            s_importSnap->cpuTables = s.cpuTables;
        }
    }

    static void restoreAndFreeImportSnap()
    {
        if (s_importSnap == NULL)
        {
            return;
        }
        Settings& s = main::settings();
        u8 liveRespawnDrop = s.recording.respawnAutoDrop;
        u8 liveSsRng = s.recording.savestateRng;
        s.recording = s_importSnap->recording;
        s.recording.respawnAutoDrop = liveRespawnDrop;
        s.recording.savestateRng = liveSsRng;
        s.cpu = s_importSnap->cpu;
        s.cpuTables = s_importSnap->cpuTables;
#ifdef __MWERKS__
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_importSnap));
#else
        s_importSnap = NULL;
#endif
    }

    void recordingSavedView(Settings& out)
    {
        if (s_importSnap == NULL)
        {
            return;
        }
        u8 liveRespawnDrop = out.recording.respawnAutoDrop;
        u8 liveSsRng = out.recording.savestateRng;
        out.recording = s_importSnap->recording;
        out.recording.respawnAutoDrop = liveRespawnDrop;
        out.recording.savestateRng = liveSsRng;
        out.cpu = s_importSnap->cpu;
        out.cpuTables = s_importSnap->cpuTables;
    }

    static void releaseImportStorageIfMine()
    {
        if (s_importAllocatedStorage)
        {
            record::storageFree();
            s_importAllocatedStorage = false;
        }
    }

    // ---- the temporary buffer ----

    static u8* allocTemp(u32 bytes, bool quiet = false)
    {
        void* p = bytes <= kTempMax ? game::allocNetworkReserve(bytes, kTempReserve, false) : NULL;
        if (p == NULL && !quiet)
        {
            game::HeapUsage u;
            u.allocated = 0;
            u.largest = 0;
            game::heapUsage(kTempHeap, u);
            TM_LOG("storage: no buffer of %x in %s (blocks %u, largest %x)\n", bytes, game::heapName(kTempHeap),
                   u.allocated, u.largest);
        }
        return static_cast<u8*>(p);
    }

    static void freeTemp()
    {
        if (s_buffer != NULL)
        {
            free(s_buffer);
            s_buffer = NULL;
        }
    }

    // ---- the match ----

    static u8* modePlayer(int player)
    {
        GameGlobal* g = g_GameGlobal;
        if (player < 0 || player >= kPorts || !game::isRam(g) || !game::isRam(g->m_modeMelee))
        {
            return NULL;
        }
        return reinterpret_cast<u8*>(g->m_modeMelee) + kModePlayers + player * kPlayerSize;
    }

    // The character select's record of the player of that kind and state
    // (its icon puts the tokens back after the match; +5 and +6 make the
    // same costume again). False if it holds none.
    static bool selectOf(u8 kind, u8 state, u8& icon, u8* select)
    {
        GameGlobal* g = g_GameGlobal;
        icon = kind;
        if (game::isRam(g) && game::isRam(g->m_selCharData))
        {
            u8* sel = reinterpret_cast<u8*>(g->m_selCharData);
            for (int n = 0; n < kPorts; n++)
            {
                u8* p = sel + kSelPlayers + n * kPlayerSize;
                if (p[kPlayerKind] == kind && p[kPlayerState] == state)
                {
                    icon = static_cast<u8>(game::wordAt(sel, kSelIcons + 4 * n) >> 8);
                    select[0] = p[kPlayerColorFile];
                    select[1] = p[kPlayerColor];
                    return true;
                }
            }
        }
        return false;
    }

    // ---- export ----

    static bool samePacked(const record::Packed& a, const record::Packed& b)
    {
        return a.buttons == b.buttons && a.x == b.x && a.y == b.y && a.cx == b.cx && a.cy == b.cy && a.lr == b.lr
               && a.press == b.press;
    }

    static u32 rleRunCount(const record::Slot& s)
    {
        if (s.end <= s.start)
        {
            return 0;
        }
        u32 runs = 1;
        for (u32 i = static_cast<u32>(s.start) + 1u; i < static_cast<u32>(s.end); i++)
        {
            if (!samePacked(s.frames[i], s.frames[i - 1]))
            {
                runs++;
            }
        }
        return runs;
    }

    static u32 rlePayloadBytes(u32 runs)
    {
        u32 body = 4u + 10u * runs;
        return (body + 3u) & ~3u;
    }

    static u32 slotHeaderAndTablesBytes(const record::Slot& s)
    {
        u32 n = sizeof(SlotHead) + 8u * s.lrCount;
        for (int k = 0; k < record::kTables; k++)
        {
            n += 4u * s.count[k];
        }
        return n;
    }

    static u32 slotBytes(const record::Slot& s)
    {
        return slotHeaderAndTablesBytes(s) + 8u * (s.end - s.start);
    }

    static u32 slotBytesV2(const record::Slot& s, bool& useRle, u32& outRuns)
    {
        u32 rawPay = 8u * (s.end - s.start);
        outRuns = rleRunCount(s);
        u32 rlePay = rlePayloadBytes(outRuns);
        useRle = outRuns > 0 && rlePay < rawPay;
        return slotHeaderAndTablesBytes(s) + (useRle ? rlePay : rawPay);
    }

    static const char* shortFighterTag(u8 kind, char* fallback, u32 cap)
    {
        static const char kTags[] =
            "Mario\0DK\0Link\0Samus\0ZSS\0Yoshi\0Kirby\0Fox\0Pika\0Luigi\0"
            "Falcon\0Ness\0Bowser\0Peach\0Zelda\0Sheik\0ICs\0Popo\0Nana\0Marth\0"
            "GnW\0Falco\0Ganon\0Wario\0MK\0Pit\0Olimar\0Lucas\0Diddy\0Zard\0"
            "Zard\0Squirt\0Squirt\0Ivy\0Ivy\0Dedede\0Lucar\0Ike\0ROB\0Puff\0"
            "TLink\0Wolf\0Snake\0Sonic\0GigaB\0WMan\0\0\0\0\0Roy\0Mewtwo\0\0Knuck\0";
        if (kind < 54u)
        {
            const char* p = kTags;
            for (u8 i = 0; i < kind; i++)
            {
                while (*p++ != '\0') {}
            }
            if (p[0] != '\0')
            {
                return p;
            }
        }
        snprintf(fallback, cap, "F%u", static_cast<unsigned>(kind));
        return fallback;
    }

    static const char* shortStageTag(u16 stage, char* fallback, u32 cap)
    {
        struct StageTag {
            u8 kind;
            const char* tag;
        };
        static const StageTag kTags[] = {
            {0x01, "BF"},   {0x02, "FD"},    {0x03, "Delf"},  {0x04, "LM"},    {0x05, "MC"},
            {0x06, "BC"},   {0x07, "KJ"},    {0x0D, "YI"},    {0x0E, "Halb"},  {0x13, "Lylat"},
            {0x19, "CS"},   {0x1C, "WL"},    {0x1D, "DP"},    {0x1F, "FoD"},   {0x21, "SV"},
            {0x23, "GHZ"},  {0x2A, "YS"},    {0x2D, "DL"},    {0x2E, "PS2"},   {0x37, "Train"},
        };
        for (u32 i = 0; i < sizeof(kTags) / sizeof(kTags[0]); i++)
        {
            if (kTags[i].kind == stage)
            {
                return kTags[i].tag;
            }
        }
        snprintf(fallback, cap, "S%02X", static_cast<unsigned>(stage & 0xFFu));
        return fallback;
    }

    // Coerce exported or imported Recording settings into ready-to-play Playback
    // + Auto Restore so loading any .tmr plays cleanly on frame 1 (never dead
    // Off or self-overwriting Record/Re-Record/Control).
    static void coerceReadyPlayback(Settings& s, u32 hmnMask, u32 cpuMask)
    {
        main::RecordingSettings& r = s.recording;
        if (hmnMask != 0u)
        {
            r.hmnMode = 2u; // Playback
            if (r.hmnSlot == 0u)
            {
                if (record::popcount12(hmnMask) < 2)
                {
                    r.hmnSlot = record::firstOccupiedSlotStored(hmnMask);
                }
            }
            else if (r.hmnSlot > 12u || (hmnMask & (1u << (r.hmnSlot - 1u))) == 0u)
            {
                r.hmnSlot = record::firstOccupiedSlotStored(hmnMask);
            }
        }
        else
        {
            r.hmnMode = 0u;
            r.hmnSlot = 1u;
        }
        if (cpuMask != 0u)
        {
            r.cpuMode = 3u; // Playback
            s.cpu.options.control = cpu::kControlLab;
            if (r.cpuSlot == 0u)
            {
                if (record::popcount12(cpuMask) < 2)
                {
                    r.cpuSlot = record::firstOccupiedSlotStored(cpuMask);
                }
            }
            else if (r.cpuSlot > 12u || (cpuMask & (1u << (r.cpuSlot - 1u))) == 0u)
            {
                r.cpuSlot = record::firstOccupiedSlotStored(cpuMask);
            }
        }
        else
        {
            r.cpuMode = 0u;
            r.cpuSlot = 1u;
        }
        if (r.loop == 0u && r.autoRestore == 0u && (hmnMask != 0u || cpuMask != 0u))
        {
            r.autoRestore = 1u; // Auto Restore
        }
        s.cpu.options.controlledBy = 0u;
    }

    static void fileName(char* out, const OSCalendarTime& t, u8 hmnKind, u8 cpuKind, u16 stage)
    {
        char fbH[8], fbC[8], fbS[8];
        const char* p1 = shortFighterTag(hmnKind, fbH, sizeof(fbH));
        const char* p2 = shortFighterTag(cpuKind, fbC, sizeof(fbC));
        const char* st = shortStageTag(stage, fbS, sizeof(fbS));
        // 31-char filename cap (<= 27 char stem + ".tmr", <= 24 char stem + "-99.tmr").
        char base[28];
        snprintf(base, sizeof(base), "%s-%s-%s-%02d%02d-%02d%02d", p1, p2, st, t.month + 1, t.mday, t.hour, t.min);
        snprintf(out, kNameMax, "%s%s", base, kRecordingSuffix);
        for (int i = 2; i < 100 && exists(out); i++)
        {
            char trimmed[25];
            snprintf(trimmed, sizeof(trimmed), "%s", base);
            snprintf(out, kNameMax, "%s-%d%s", trimmed, i, kRecordingSuffix);
        }
    }

    static void failNotice(bool isExport, const char* msg)
    {
        notice(kNoticeError, isExport ? "Export failed: %s" : "Import failed: %s", msg);
    }

    bool exportAvailable()
    {
        return record::positionsSaved();
    }

    bool exportRecording(bool fromMatchReplay)
    {
        if (s_phase != kIdle || s_jobStale || s_job.busy())
        {
            notice(kNoticeWarn, "The SD card is busy: try again");
            return false;
        }
        record::LitePlacement place[2];
        record::Players who;
        if (!record::liteGet(place, who))
        {
            notice(kNoticeError, "Export: save positions first");
            return false;
        }
        int w = writable();
        if (w != kOk)
        {
            failNotice(true, resultText(w));
            return false;
        }
        u8* hmn = modePlayer(who.hmn);
        u8* cpu = modePlayer(who.cpu);
        GameGlobal* g = g_GameGlobal;
        if (hmn == NULL || cpu == NULL)
        {
            failNotice(true, "no match setup");
            return false;
        }

        u32 slots = 0;
        u32 areasSize = areasRoom(kRecordingAreas);
        u32 baseSize = sizeof(FileHeader) + sizeof(RecordingInfo) + sizeof(RecordingHead) + areasSize
                       + 2 * sizeof(Placement);
        u32 rawSize = baseSize;
        u32 v2Size = baseSize;
        bool anyHighSlot = false;
        u32 exportMask[record::kSides] = {0u, 0u};
        for (int side = 0; side < record::kSides; side++)
        {
            for (int i = 0; i < record::kSlotCount; i++)
            {
                const record::Slot* s = record::slotAt(side, i);
                if (s != NULL && !record::slotEmpty(*s) && s->end <= record::kMaxFrames)
                {
                    exportMask[side] |= (1u << i);
                    if (i >= 6)
                    {
                        anyHighSlot = true;
                    }
                    bool useRle = false;
                    u32 runs = 0;
                    rawSize += slotBytes(*s);
                    v2Size += slotBytesV2(*s, useRle, runs);
                    slots++;
                }
            }
        }
        bool useV2 = anyHighSlot || rawSize > kTempMax;
        u32 size = useV2 ? v2Size : rawSize;
        if (size > kTempMax)
        {
            failNotice(true, "the recording is too long");
            return false;
        }
        s_buffer = allocTemp(padded(size));
        if (s_buffer == NULL)
        {
            failNotice(true, resultText(kNoMemory));
            return false;
        }
        memset(s_buffer, 0, padded(size));

        OSCalendarTime t;
        OSTicksToCalendarTime(OSGetTime(), &t);
        const u8* mode = reinterpret_cast<const u8*>(g->m_modeMelee);
        u16 stage = *reinterpret_cast<const u16*>(mode + kModeStage);
        fileName(s_name, t, hmn[kPlayerKind], cpu[kPlayerKind], stage);
        RecordingInfo* info = reinterpret_cast<RecordingInfo*>(s_buffer + sizeof(FileHeader));
        for (u32 i = 0; i + 1 < sizeof(info->name) && s_name[i] != '\0' && s_name[i] != '.'; i++)
        {
            info->name[i] = s_name[i];
        }
        info->hmnKind = hmn[kPlayerKind];
        info->hmnColorFile = hmn[kPlayerColorFile];
        info->hmnColor = hmn[kPlayerColor];
        info->cpuKind = cpu[kPlayerKind];
        info->cpuColorFile = cpu[kPlayerColorFile];
        info->cpuColor = cpu[kPlayerColor];
        bool found = selectOf(hmn[kPlayerKind], hmn[kPlayerState], info->hmnIcon, info->hmnSelect);
        found = selectOf(cpu[kPlayerKind], cpu[kPlayerState], info->cpuIcon, info->cpuSelect) && found;
        info->hasSelect = found ? 1 : 0;
        info->stage = stage;
        u32 altAddr = game::code_probe::resolveMatchedAltStage();
        info->altStage = altAddr != 0u ? *reinterpret_cast<const volatile u16*>(altAddr) : 0u;
        info->hazardOff = (mode[kModeHazardFlags] & kModeHazardOffBit) != 0 ? 1 : 0;
        info->year = static_cast<u16>(t.year);
        info->month = static_cast<u8>(t.month + 1);
        info->day = static_cast<u8>(t.mday);
        info->hour = static_cast<u8>(t.hour);
        info->minute = static_cast<u8>(t.min);
        info->second = static_cast<u8>(t.sec);
        info->reserved[0] = fromMatchReplay ? static_cast<u8>(kRecordingInfoFlagReplayMoment) : 0u;

        Settings& cur = main::settings();
        const u8 savedHmnMode = cur.recording.hmnMode;
        const u8 savedHmnSlot = cur.recording.hmnSlot;
        const u8 savedCpuMode = cur.recording.cpuMode;
        const u8 savedCpuSlot = cur.recording.cpuSlot;
        const u8 savedAutoRestore = cur.recording.autoRestore;
        const u8 savedCpuCtrl = cur.cpu.options.control;
        const u8 savedControlledBy = cur.cpu.options.controlledBy;
        coerceReadyPlayback(cur, exportMask[0], exportMask[1]);

        u32 at = sizeof(FileHeader) + sizeof(RecordingInfo);
        RecordingHead* head = reinterpret_cast<RecordingHead*>(s_buffer + at);
        at += sizeof(RecordingHead);
        u16 areas = 0;
        u32 n = writeAreas(s_buffer + at, areasSize, at, reinterpret_cast<const u8*>(&cur),
                           kRecordingAreas, areas);
        cur.recording.hmnMode = savedHmnMode;
        cur.recording.hmnSlot = savedHmnSlot;
        cur.recording.cpuMode = savedCpuMode;
        cur.recording.cpuSlot = savedCpuSlot;
        cur.recording.autoRestore = savedAutoRestore;
        cur.cpu.options.control = savedCpuCtrl;
        cur.cpu.options.controlledBy = savedControlledBy;
        if (n != areasSize)
        {
            freeTemp();
            failNotice(true, "the settings did not fit");
            return false;
        }
        at += n;
        head->areaCount = areas;
        head->slotCount = static_cast<u16>(slots);
        head->placements = at;
        for (int i = 0; i < 2; i++)
        {
            Placement* p = reinterpret_cast<Placement*>(s_buffer + at);
            p->x = place[i].x;
            p->y = place[i].y;
            p->z = place[i].z;
            p->lr = place[i].lr;
            p->damage = place[i].damage;
            p->shield = place[i].haveShield ? place[i].shield : 0.0f;
            p->haveShield = place[i].haveShield ? 1 : 0;
            p->air = place[i].air ? 1u : 0u;
            s8 j = place[i].jumpsUsed;
            p->jumpsUsed = static_cast<u8>(j < 0 ? 0 : (j > 15 ? 15 : j));
            at += sizeof(Placement);
        }
        u32 longest = 0;
        for (int side = 0; side < record::kSides; side++)
        {
            for (int i = 0; i < record::kSlotCount; i++)
            {
                const record::Slot* s = record::slotAt(side, i);
                if ((exportMask[side] & (1u << i)) == 0u || s == NULL || record::slotEmpty(*s)
                    || s->end > record::kMaxFrames)
                {
                    continue;
                }
                bool slotRle = false;
                u32 runs = 0;
                u32 need = useV2 ? slotBytesV2(*s, slotRle, runs) : slotBytes(*s);
                if (at + need > size)
                {
                    break;
                }
                SlotHead* sh = reinterpret_cast<SlotHead*>(s_buffer + at);
                sh->side = static_cast<u8>(side | (slotRle ? kSlotSideRle : 0));
                sh->index = static_cast<u8>(i);
                sh->start = s->start;
                sh->end = s->end;
                for (int k = 0; k < record::kTables; k++)
                {
                    sh->count[k] = s->count[k];
                }
                sh->lrCount = s->lrCount;
                sh->lossy = s->lossy;
                at += sizeof(SlotHead);
                for (int k = 0; k < record::kTables; k++)
                {
                    memcpy(s_buffer + at, s->table[k], 4u * s->count[k]);
                    at += 4u * s->count[k];
                }
                memcpy(s_buffer + at, s->lr, 8u * s->lrCount);
                at += 8u * s->lrCount;
                if (slotRle)
                {
                    *reinterpret_cast<u32*>(s_buffer + at) = runs;
                    at += 4u;
                    u32 iFrame = s->start;
                    while (iFrame < s->end)
                    {
                        const record::Packed& pf = s->frames[iFrame];
                        u32 runLen = 1;
                        while (iFrame + runLen < s->end && samePacked(s->frames[iFrame + runLen], pf))
                        {
                            runLen++;
                        }
                        RleFrameRun* rr = reinterpret_cast<RleFrameRun*>(s_buffer + at);
                        rr->runLen = static_cast<u16>(runLen);
                        rr->buttons = pf.buttons;
                        rr->x = pf.x;
                        rr->y = pf.y;
                        rr->cx = pf.cx;
                        rr->cy = pf.cy;
                        rr->lr = pf.lr;
                        rr->press = pf.press;
                        at += sizeof(RleFrameRun);
                        iFrame += runLen;
                    }
                    if ((runs & 1u) != 0u)
                    {
                        s_buffer[at++] = 0;
                        s_buffer[at++] = 0;
                    }
                }
                else
                {
                    memcpy(s_buffer + at, &s->frames[s->start], 8u * (s->end - s->start));
                    at += 8u * (s->end - s->start);
                }
                longest = s->end > longest ? s->end : longest;
                if (side == 0)
                {
                    if (i < 8) info->hmnSlots |= static_cast<u8>(1u << i);
                    else info->hmnSlotsHi |= static_cast<u8>(1u << (i - 8));
                }
                else
                {
                    if (i < 8) info->cpuSlots |= static_cast<u8>(1u << i);
                    else info->cpuSlotsHi |= static_cast<u8>(1u << (i - 8));
                }
            }
        }
        info->frames = static_cast<u16>(longest);
        FileHeader* h = reinterpret_cast<FileHeader*>(s_buffer);
        h->magic = kRecordingMagic;
        h->format = useV2 ? kRecordingFormatV2 : kRecordingFormat;
        h->headerSize = sizeof(FileHeader);
        h->size = at;
        h->checksum = checksum(s_buffer + kChecksumFrom, at - kChecksumFrom);
        s_size = at;
        TM_LOG("storage: export %s: kinds %u/%u, costumes %u.%u/%u.%u (select %u: %u.%u/%u.%u), icons %x/%x, stage %u "
               "alt %x hazOff %u, %u slots, %u frames, %u bytes\n",
               s_name, info->hmnKind, info->cpuKind, info->hmnColorFile, info->hmnColor, info->cpuColorFile,
               info->cpuColor, info->hasSelect, info->hmnSelect[0], info->hmnSelect[1], info->cpuSelect[0],
               info->cpuSelect[1], info->hmnIcon, info->cpuIcon, stage, info->altStage, info->hazardOff, slots,
               longest, at);
        if (!s_job.makeFolder())
        {
            freeTemp();
            notice(kNoticeWarn, "The SD card is busy: try again");
            return false;
        }
        s_phase = kExportFolder;
        return true;
    }

    // ---- import ----

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool finiteIn(float v, float lo, float hi)
    {
        union {
            float f;
            u32 u;
        } bits;
        bits.f = v;
        if ((bits.u & 0x7F800000u) == 0x7F800000u)
        {
            return false; // NaN or Inf
        }
        return v >= lo && v <= hi;
    }

    static bool finiteBitsIn(u32 u, float lo, float hi)
    {
        union {
            float f;
            u32 u;
        } bits;
        bits.u = u;
        return finiteIn(bits.f, lo, hi);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool validSlot(const u8* f, u32 size, u32& at, u16 format)
    {
        if (at > size || size - at < sizeof(SlotHead))
        {
            return false;
        }
        const SlotHead* sh = reinterpret_cast<const SlotHead*>(f + at);
        bool rle = (sh->side & kSlotSideRle) != 0u;
        u8 side = static_cast<u8>(sh->side & ~kSlotSideRle);
        if (format < kRecordingFormatV2 && (rle || sh->index >= 6))
        {
            return false;
        }
        if (side >= record::kSides || sh->index >= record::kSlotCount || sh->lrCount > record::kPaletteSize
            || sh->end > record::kMaxFrames || sh->end <= sh->start)
        {
            return false;
        }
        u32 floats = 0;
        for (int t = 0; t < record::kTables; t++)
        {
            if (sh->count[t] > record::kPaletteSize)
            {
                return false;
            }
            floats += sh->count[t];
        }
        u32 frames = sh->end - sh->start;
        u32 headAndTables = sizeof(SlotHead) + 4u * floats + 8u * sh->lrCount;
        if (size - at < headAndTables)
        {
            return false;
        }
        u32 cur = at + sizeof(SlotHead);
        for (int t = 0; t < record::kTables; t++)
        {
            const u32* tab = reinterpret_cast<const u32*>(f + cur);
            for (u16 i = 0; i < sh->count[t]; i++)
            {
                if (!finiteBitsIn(tab[i], -2.0f, 2.0f))
                {
                    return false;
                }
            }
            cur += 4u * sh->count[t];
        }
        const u32* lr = reinterpret_cast<const u32*>(f + cur);
        for (u32 i = 0; i < 2u * sh->lrCount; i++)
        {
            if (!finiteBitsIn(lr[i], -2.0f, 2.0f))
            {
                return false;
            }
        }
        cur += 8u * sh->lrCount;
        if (!rle)
        {
            u32 pay = 8u * frames;
            if (size - cur < pay)
            {
                return false;
            }
            const record::Packed* packed = reinterpret_cast<const record::Packed*>(f + cur);
            for (u32 i = 0; i < frames; i++)
            {
                if (packed[i].x >= sh->count[record::kTableX] || packed[i].y >= sh->count[record::kTableY]
                    || packed[i].cx >= sh->count[record::kTableCx] || packed[i].cy >= sh->count[record::kTableCy]
                    || packed[i].lr >= sh->lrCount)
                {
                    return false;
                }
            }
            at = cur + pay;
            return true;
        }
        if (size - cur < 4u)
        {
            return false;
        }
        u32 runs = *reinterpret_cast<const u32*>(f + cur);
        if (runs == 0u || runs > frames)
        {
            return false;
        }
        u32 pad = (runs & 1u) != 0u ? 2u : 0u;
        u32 pay = 4u + 10u * runs + pad;
        if (size - cur < pay)
        {
            return false;
        }
        const RleFrameRun* rr = reinterpret_cast<const RleFrameRun*>(f + cur + 4u);
        u32 total = 0;
        for (u32 i = 0; i < runs; i++)
        {
            if (rr[i].runLen == 0u || rr[i].runLen > frames - total)
            {
                return false;
            }
            if (rr[i].x >= sh->count[record::kTableX] || rr[i].y >= sh->count[record::kTableY]
                || rr[i].cx >= sh->count[record::kTableCx] || rr[i].cy >= sh->count[record::kTableCy]
                || rr[i].lr >= sh->lrCount)
            {
                return false;
            }
            total += rr[i].runLen;
        }
        if (total != frames)
        {
            return false;
        }
        if (pad == 2u && (f[cur + pay - 2u] != 0u || f[cur + pay - 1u] != 0u))
        {
            return false;
        }
        at = cur + pay;
        return true;
    }

    static bool validPlacement(const Placement& p)
    {
        return finiteIn(p.x, -10000.0f, 10000.0f) && finiteIn(p.y, -10000.0f, 10000.0f)
               && finiteIn(p.z, -10000.0f, 10000.0f) && finiteIn(p.lr, -1.0f, 1.0f)
               && finiteIn(p.damage, 0.0f, 999.0f)
               && (p.haveShield == 0 || finiteIn(p.shield, -200.0f, 200.0f))
               && p.air <= 1u && p.jumpsUsed <= 15u;
    }

    static const char* applyImport(const u8* f, u32 size)
    {
        u32 table = kRecordingHeadBytes;
        if (size < kRecordingMinBytes)
        {
            return "the file is damaged";
        }
        const FileHeader* fh = reinterpret_cast<const FileHeader*>(f);
        const RecordingInfo* info = reinterpret_cast<const RecordingInfo*>(f + sizeof(FileHeader));
        const RecordingHead* head = reinterpret_cast<const RecordingHead*>(f + sizeof(FileHeader) + sizeof(RecordingInfo));
        if (!validAreas(f, size, table, head->areaCount))
        {
            return "the file is damaged";
        }
        u32 minPlacements = table + static_cast<u32>(head->areaCount) * sizeof(AreaEntry);
        if ((head->placements & 3u) != 0u || head->placements < minPlacements || head->placements > size
            || size - head->placements < 2 * sizeof(Placement))
        {
            return "the file is damaged";
        }
        const Placement* p = reinterpret_cast<const Placement*>(f + head->placements);
        if (!validPlacement(p[0]) || !validPlacement(p[1]))
        {
            return "the file is damaged";
        }
        // Validate every slot before mutating any slot or setting.
        u32 checkAt = head->placements + 2 * sizeof(Placement);
        for (u16 k = 0; k < head->slotCount; k++)
        {
            if (!validSlot(f, size, checkAt, fh->format))
            {
                return "the file is damaged";
            }
        }
        if (!record::storageReady())
        {
            return "no room for the recording in memory";
        }
        for (int side = 0; side < record::kSides; side++)
        {
            for (int i = 0; i < record::kSlotCount; i++)
            {
                record::slotClear(*record::slotAt(side, i));
            }
        }
        u32 at = head->placements + 2 * sizeof(Placement);
        u32 decodedHmnMask = 0u;
        u32 decodedCpuMask = 0u;
        for (u16 k = 0; k < head->slotCount; k++)
        {
            const SlotHead* sh = reinterpret_cast<const SlotHead*>(f + at);
            bool rle = (sh->side & kSlotSideRle) != 0u;
            u8 side = static_cast<u8>(sh->side & ~kSlotSideRle);
            if (side == 0u)
            {
                decodedHmnMask |= (1u << sh->index);
            }
            else
            {
                decodedCpuMask |= (1u << sh->index);
            }
            u32 frames = sh->end - sh->start;
            record::Slot* s = record::slotAt(side, sh->index);
            at += sizeof(SlotHead);
            for (int t = 0; t < record::kTables; t++)
            {
                memset(s->table[t], 0, sizeof(s->table[t]));
                memcpy(s->table[t], f + at, 4u * sh->count[t]);
                s->count[t] = sh->count[t];
                at += 4u * sh->count[t];
            }
            memset(s->lr, 0, sizeof(s->lr));
            memcpy(s->lr, f + at, 8u * sh->lrCount);
            s->lrCount = sh->lrCount;
            at += 8u * sh->lrCount;
            if (rle)
            {
                u32 runs = *reinterpret_cast<const u32*>(f + at);
                at += 4u;
                const RleFrameRun* rr = reinterpret_cast<const RleFrameRun*>(f + at);
                u32 dst = sh->start;
                for (u32 r = 0; r < runs; r++)
                {
                    record::Packed pf;
                    pf.buttons = rr[r].buttons;
                    pf.x = rr[r].x;
                    pf.y = rr[r].y;
                    pf.cx = rr[r].cx;
                    pf.cy = rr[r].cy;
                    pf.lr = rr[r].lr;
                    pf.press = rr[r].press;
                    for (u16 c = 0; c < rr[r].runLen; c++)
                    {
                        s->frames[dst++] = pf;
                    }
                }
                at += 10u * runs + ((runs & 1u) != 0u ? 2u : 0u);
            }
            else
            {
                memcpy(&s->frames[sh->start], f + at, 8u * frames);
                at += 8u * frames;
            }
            s->start = sh->start;
            s->end = sh->end;
            s->lossy = sh->lossy;
        }
        // The Recording, CPU Options and CPU tables areas (kRecordingAreas;
        // the CPU's damage and lock stay). Reset kRecordingAreas to defaults
        // first so missing, shorter, or generation-mismatched areas never
        // inherit stale bytes from a prior match.
        Settings& s = main::settings();
        captureImportSnap(s);
        u16 percent = s.cpu.percent;
        u8 lock = s.cpu.lockPercent;
        u8 savedRespawnDrop = s.recording.respawnAutoDrop;
        u8 savedSsRng = s.recording.savestateRng;
        u8 savedTechTrackerOsd = s.cpu.options.techTrackerOsd;
        main::resetSettingsAreas(kRecordingAreas);
        AreaStats stats;
        if (!readAreas(f, size, table, head->areaCount, reinterpret_cast<u8*>(&s), kRecordingAreas, stats))
        {
            restoreAndFreeImportSnap();
            s.cpu.percent = percent;
            s.cpu.lockPercent = lock;
            return "the file is damaged";
        }
        s.cpu.percent = percent;
        s.cpu.lockPercent = lock;
        s.recording.respawnAutoDrop = savedRespawnDrop;
        s.recording.savestateRng = savedSsRng;
        s.cpu.options.techTrackerOsd = savedTechTrackerOsd;
        ui::clampSettings();
        main::sanitizeSettings(s);
        coerceReadyPlayback(s, decodedHmnMask, decodedCpuMask);
        cpu::advancedAttach();

        record::LitePlacement place[2];
        for (int i = 0; i < 2; i++)
        {
            place[i].x = p[i].x;
            place[i].y = p[i].y;
            place[i].z = p[i].z;
            place[i].lr = p[i].lr;
            place[i].damage = p[i].damage;
            place[i].shield = p[i].haveShield != 0 ? p[i].shield : 0.0f;
            place[i].haveShield = p[i].haveShield != 0;
            place[i].air = p[i].air != 0u;
            place[i].jumpsUsed = static_cast<s8>(p[i].jumpsUsed);
        }
        record::importStart(place);
        char name[sizeof(info->name)];
        u32 n = 0;
        while (n + 1 < sizeof(name) && info->name[n] != '\0')
        {
            name[n] = info->name[n];
            n++;
        }
        name[n] = '\0';
        TM_LOG("storage: import %s: kinds %u/%u, stage %u, %u slots, %u frames; areas %u copied, %u reset\n", s_name,
               info->hmnKind, info->cpuKind, info->stage, head->slotCount, info->frames, stats.copied, stats.reset);
        notice(kNoticeOk, "Loaded %s", name);
        return NULL;
    }

    static void startImportRead()
    {
        game::MatchState m = game::matchState();
        if (!m.running || m.paused || lab::menuOpen())
        {
            return;
        }
        if (s_jobStale || s_job.busy())
        {
            return;
        }
        bool last = ++s_waited >= kImportWaitFrames || record::storageGaveUp();
        if (!record::storageReady())
        {
            if (record::storageAllocate(!last))
            {
                s_importAllocatedStorage = true;
            }
        }
        if (!record::storageReady() && !last)
        {
            return;
        }
        s_buffer = record::storageReady() ? allocTemp(padded(s_size), !last) : NULL;
        if (s_buffer == NULL && !last)
        {
            return;
        }
        if (s_buffer == NULL)
        {
            releaseImportStorageIfMine();
            s_phase = kIdle;
            TM_LOG("storage: import %s gave up after %d frames: no room\n", s_name, s_waited);
            failNotice(false, resultText(kNoMemory));
            return;
        }
        if (!s_job.read(s_name, s_buffer, s_size))
        {
            freeTemp();
            releaseImportStorageIfMine();
            s_phase = kIdle;
            failNotice(false, resultText(kBusy));
            return;
        }
        s_phase = kImportRead;
    }

    static void importRead(int result, int status)
    {
        const char* why = NULL;
        if (result != kOk)
        {
            TM_LOG("storage: import %s: read status %d\n", s_name, status);
            why = resultText(result == kMissing ? kCorrupt : result);
        }
        else
        {
            int r = checkRecordingHeader(s_buffer, s_size, true);
            u32 checkedSize = r == kOk ? reinterpret_cast<const FileHeader*>(s_buffer)->size : s_size;
            why = r != kOk ? resultText(r) : applyImport(s_buffer, checkedSize);
        }
        freeReadBuffer(s_buffer, result, status);
        s_phase = kIdle;
        if (why != NULL)
        {
            releaseImportStorageIfMine();
            TM_LOG("storage: import %s failed: %s\n", s_name, why);
            failNotice(false, why);
        }
        else
        {
            s_importAllocatedStorage = false;
        }
    }

    // ---- per frame ----

    void recordingAttach(u8* block)
    {
        s_phase = kIdle;
        s_jobStale = s_job.busy();
        s_buffer = NULL;
        s_importAllocatedStorage = false;
        Handoff* h = blockHandoff(block);
        if (h == NULL || h->magic != kHandoffMagic)
        {
            return;
        }
        // Taken once, whatever happens next.
        h->magic = 0;
        u32 n = 0;
        while (n + 1 < kNameMax && h->name[n] != '\0')
        {
            s_name[n] = h->name[n];
            n++;
        }
        s_name[n] = '\0';
        s_size = h->size;
        if (s_size < kRecordingListBytes || s_size > kTempMax)
        {
            TM_LOG("storage: import %s refused: size %u\n", s_name, s_size);
            return;
        }
        s_phase = kImportWait;
        s_waited = 0;
        TM_LOG("storage: import %s (%u bytes) waits for the match\n", s_name, s_size);
    }

    void recordingUpdate()
    {
        int result = kOk;
        int status = 0;
        if (s_jobStale)
        {
            if (!s_job.poll(result, status))
            {
                return;
            }
            s_jobStale = false;
        }
        if (s_phase == kImportWait)
        {
            startImportRead();
            return;
        }
        if (s_phase == kIdle || !s_job.poll(result, status))
        {
            return;
        }
        switch (s_phase)
        {
        case kExportFolder:
            if (!s_job.write(s_name, s_buffer, s_size))
            {
                freeTemp();
                s_phase = kIdle;
                failNotice(true, resultText(kBusy));
                break;
            }
            s_phase = kExportWrite;
            break;
        case kExportWrite:
            freeTemp();
            s_phase = kIdle;
            if (result == kOk)
            {
                TM_LOG("storage: exported %s (%u bytes)\n", s_name, s_size);
                notice(kNoticeOk, "Exported! Load via Mode Select -> Saved Lab Setups");
            }
            else
            {
                TM_LOG("storage: export %s failed: status %d\n", s_name, status);
                failNotice(true, resultText(result));
            }
            break;
        case kImportRead:
            importRead(result, status);
            break;
        default:
            break;
        }
    }

    void recordingDetach()
    {
        int status = 0;
        if (s_phase == kExportFolder || s_phase == kExportWrite || s_phase == kImportRead)
        {
            int r = s_job.wait(kWaitMs, status);
            if (s_phase == kExportFolder && r != kBusy)
            {
                r = s_job.write(s_name, s_buffer, s_size) ? s_job.wait(kWaitMs, status) : kWriteFailed;
            }
            if (r == kBusy)
            {
                s_jobStale = true;
            }
            TM_LOG("storage: %s finished at detach: %s\n", s_phase == kImportRead ? "import" : "export",
                   resultText(r));
            if (s_phase == kImportRead)
            {
                freeReadBuffer(s_buffer, r, status);
            }
            else if (r == kBusy)
            {
                // Never free memory the file thread may still use.
                s_buffer = NULL;
            }
        }
        freeTemp();
        restoreAndFreeImportSnap();
        s_importAllocatedStorage = false;
        s_phase = kIdle;
    }
}
}
