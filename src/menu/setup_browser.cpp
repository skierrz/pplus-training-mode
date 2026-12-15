#include "menu/setup_browser.h"

#include <cstdio>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>

#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/storage/block.h"
#include "main/storage/file_io.h"
#include "main/storage/format.h"
#include "main/ui/style.h"
#include "menu/game/training.h"
#include "menu/menu_strings.h"
#include "menu/menu_ui.h"
#include "menu/names.h"
#include "menu/services.h"
#include "menu/sound.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/game/pad_map.h"
#include "shared/log.h"

namespace tm {
namespace menu {
namespace setupBrowser {
    using namespace ui::style;
    using storage::Job;

    enum {
        kStickDeadZone = 40,
        kMaxEntries = 70, // seven pages of 10
        kPageRows = kVisibleRows,
        kWaitMs = 5000,
        // A whole file is checked in one block of the Network heap, leaving
        // kTempReserve (512 KiB) free so costume decompression and any
        // transient SD buffers coexist cleanly.
        kTempMax = 0x30000,
        kTempReserve = 0x80000,
        // Text slots after the training menu's.
        kSlotPage = 20,
        kSlotHelp,
        kSlotRows
    };

    enum Status { kUnread, kReady, kNewer, kOlder, kDamaged };
    enum Phase { kIdle, kHeaders, kVerify, kDelete };

    enum BrowserTextId {
        kBtStillReading = 0,
        kBtSelNewer,
        kBtSelOlder,
        kBtSelDamaged,
        kBtDescNewer,
        kBtDescOlder,
        kBtDescDamaged,
        kBtCantUndo,
        kBtEmptyHead,
        kBtEmptySub1,
        kBtEmptySub2,
        kBtRowNewer,
        kBtRowOlder,
        kBtRowDamaged,
        kBtCostumeFmt,
        kBtDateFmt,
        kBtSlotsFmt,
        kBtTitle,
        kBtReplayTag,
        kBtDeleteRow,
        kBtDeleteDesc
    };

#ifndef __MWERKS__
    static const char* const kBrowserText[] = {
        "Still reading the card...",
        "Made by a newer version: update the mod to load it.",
        "Made by an older version that cannot load it.",
        "This file is damaged and cannot be loaded.",
        "Made by a newer version of the mod.",
        "Made by an older version that cannot load it.",
        "This file is damaged.",
        "This cannot be undone.",
        "No saved lab setups found on the SD card.",
        "Export one in a Training match: Lab Menu,",
        "Recording > Export Recording.",
        "Newer version",
        "Older version",
        "Damaged",
        "%s (Costume %u) vs %s (Costume %u)",
        "%s, %u-%02u-%02u %02u:%02u, %s",
        "%u %s  P1: %s  CPU: %s",
        "Saved Lab Setups",
        "  From Match Replay",
        "Delete Setup",
        "Pick a setup with Left/Right, then press A twice to delete."
    };
#endif

    static const char* btext(u32 id)
    {
#ifdef __MWERKS__
        return menuStrNth(kMs_browser, id);
#else
        return kBrowserText[id];
#endif
    }

    struct Entry {
        char file[storage::kNameMax];
        u32 size; // from the listing
        u8 status;
        storage::RecordingInfo info;
        u32 fileSize; // from the header
    };

#ifdef __MWERKS__
    static Entry* s_entries = NULL;
#else
    static Entry s_entriesStatic[kMaxEntries];
    static Entry* s_entries = s_entriesStatic;
#endif
    static int s_count = 0;
    static bool s_more = false; // the folder holds more than kMaxEntries
    static bool s_open = false;
    static int s_port = 0;
    static u32 s_controllerType = gfPadType::GCC;
    static int s_row = 0;
    static int s_deleteTarget = 0;
    static bool s_confirm = false; // delete asked
    static bool s_waitRelease = false;
    static Repeat s_repeat[4]; // up, down, left, right
    static const char* s_message = NULL;
    static bool s_messageError = false;
    static char s_messageText[80];
    static int s_phase = kIdle;
    static int s_next = 0; // header to read next
    static int s_busyRow = -1;
    static Job s_job;
    static bool s_jobStale = false;
    static u8* s_head = NULL;
    static u8* s_temp = NULL;
    static ModalAnim s_anim;
    static u8 s_slideTick = 0;

    static float rowScale()
    {
        return scaleForCap(kRowCap);
    }

    static void say(const char* format, const char* detail, bool isError = true)
    {
        snprintf(s_messageText, sizeof(s_messageText), format, detail);
        s_message = s_messageText;
        s_messageError = isError;
    }

    // ---- the list ----

    static void listed(const char* name, u32 size, void*)
    {
        if (s_entries == NULL || s_count >= kMaxEntries)
        {
            if (s_entries != NULL)
            {
                s_more = true;
            }
            return;
        }
        Entry& e = s_entries[s_count];
        u32 n = 0;
        while (name[n] != '\0' && n + 1 < sizeof(e.file))
        {
            e.file[n] = name[n];
            n++;
        }
        if (name[n] != '\0')
        {
            return; // too long to be one of ours
        }
        e.file[n] = '\0';
        e.size = size;
        e.status = kUnread;
        e.fileSize = 0;
        memset(&e.info, 0, sizeof(e.info));
        s_count++;
    }

    static int compareNames(const char* a, const char* b)
    {
        while (*a != '\0' && *a == *b)
        {
            a++;
            b++;
        }
        return static_cast<int>(static_cast<u8>(*a)) - static_cast<int>(static_cast<u8>(*b));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static bool entryNewer(const Entry& a, const Entry& b)
    {
        if ((a.status == kReady) != (b.status == kReady))
        {
            return a.status == kReady;
        }
        if (a.status == kReady)
        {
            u32 da = (static_cast<u32>(a.info.year) << 16) | (static_cast<u32>(a.info.month) << 8) | a.info.day;
            u32 db = (static_cast<u32>(b.info.year) << 16) | (static_cast<u32>(b.info.month) << 8) | b.info.day;
            if (da != db) return da > db;
            u32 ta = (static_cast<u32>(a.info.hour) << 16) | (static_cast<u32>(a.info.minute) << 8) | a.info.second;
            u32 tb = (static_cast<u32>(b.info.hour) << 16) | (static_cast<u32>(b.info.minute) << 8) | b.info.second;
            if (ta != tb) return ta > tb;
        }
        return compareNames(a.file, b.file) > 0;
    }

    // Newest first: by header timestamp once headers are loaded, falling back to filename.
    static void sortEntries()
    {
        for (int i = 1; i < s_count; i++)
        {
            Entry e;
            memcpy(&e, &s_entries[i], sizeof(Entry));
            int j = i - 1;
            while (j >= 0 && entryNewer(e, s_entries[j]))
            {
                memcpy(&s_entries[j + 1], &s_entries[j], sizeof(Entry));
                j--;
            }
            memcpy(&s_entries[j + 1], &e, sizeof(Entry));
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static int totalRows()
    {
        return s_count > 0 ? s_count + 1 : 0;
    }

    static int clampedDeleteTarget()
    {
        return (s_count > 0 && s_deleteTarget >= 0 && s_deleteTarget < s_count) ? s_deleteTarget : 0;
    }

    static void refresh()
    {
        s_count = 0;
        s_more = false;
        int n = storage::listFiles(storage::kRecordingSuffix, listed, NULL);
        s_next = 0;
        s_phase = s_count > 0 ? kHeaders : kIdle;
        int nRows = totalRows();
        if (s_row >= nRows)
        {
            s_row = nRows > 0 ? nRows - 1 : 0;
        }
        if (s_deleteTarget >= s_count)
        {
            s_deleteTarget = s_count > 0 ? s_count - 1 : 0;
        }
        s_anim.hasScroll = 0;
        if (n < 0)
        {
            say("Could not load: %s", storage::resultText(storage::cardInserted() ? storage::kMissing : storage::kNoCard));
        }
        TM_LOG("browser: %d recording(s) listed (folder %s)%s\n", s_count, n < 0 ? "unreadable" : "read",
               s_more ? ", more not shown" : "");
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void readNextHeader()
    {
        while (s_next < s_count && s_entries[s_next].status != kUnread)
        {
            s_next++;
        }
        if (s_next >= s_count)
        {
            s_phase = kIdle;
            sortEntries();
            int n[kDamaged + 1] = {0, 0, 0, 0, 0};
            for (int i = 0; i < s_count; i++)
            {
                n[s_entries[i].status]++;
            }
            TM_LOG("browser: headers read: %d ready, %d newer, %d older, %d damaged\n", n[kReady], n[kNewer],
                   n[kOlder], n[kDamaged]);
            return;
        }
        Entry& e = s_entries[s_next];
        storage::freeReadBuffer(s_head, storage::kOk, 0);
        if (e.size < storage::kRecordingListBytes)
        {
            e.status = kDamaged;
            s_next++;
            return;
        }
        s_head = storage::allocReadBuffer(storage::kRecordingListBytes);
        if (s_head == NULL || !s_job.read(e.file, s_head, storage::kRecordingListBytes))
        {
            storage::freeReadBuffer(s_head, storage::kOk, 0);
            e.status = kDamaged;
            s_next++;
        }
    }

    static void headerRead(int result, int status)
    {
        Entry& e = s_entries[s_next];
        int r = result == storage::kOk && s_head != NULL
                    ? storage::checkRecordingHeader(s_head, storage::kRecordingListBytes, false)
                    : storage::kCorrupt;
        const storage::FileHeader* h = r == storage::kOk ? reinterpret_cast<const storage::FileHeader*>(s_head) : NULL;
        e.status = r == storage::kOk ? kReady : (r == storage::kNewer ? kNewer : (r == storage::kOlder ? kOlder : kDamaged));
        if (e.status == kReady && (h->size > e.size || h->size < storage::kRecordingMinBytes))
        {
            e.status = kDamaged; // cut short
        }
        if (e.status == kReady)
        {
            memcpy(&e.info, s_head + sizeof(storage::FileHeader), sizeof(e.info));
            e.fileSize = h->size;
        }
        storage::freeReadBuffer(s_head, result, status);
        s_next++;
    }

    // ---- loading ----

    static void freeTemp()
    {
        if (s_temp != NULL)
        {
            free(s_temp);
            s_temp = NULL;
        }
    }

    static u8* allocTemp(u32 bytes)
    {
        return bytes <= kTempMax ? static_cast<u8*>(game::allocCssNetwork(bytes, false)) : NULL;
    }

    static void startVerify(int row)
    {
        Entry& e = s_entries[row];
        if (e.fileSize > kTempMax)
        {
            say("Too big to load: %s", e.file);
            return;
        }
        s_temp = allocTemp(storage::padded(e.fileSize));
        if (s_temp == NULL)
        {
            say("Could not load: %s", storage::resultText(storage::kNoMemory));
            return;
        }
        if (!s_job.read(e.file, s_temp, e.fileSize))
        {
            freeTemp();
            say("Could not load: %s", storage::resultText(storage::kBusy));
            return;
        }
        s_busyRow = row;
        s_phase = kVerify;
        s_message = "Loading...";
        s_messageError = false;
    }

    static bool startMatch(const Entry& e, bool& starting)
    {
        storage::Handoff* h = storage::blockHandoff(services().settings());
        if (h == NULL)
        {
            say("Could not load: %s", "no settings block");
            return false;
        }
        training::MatchSetup setup;
        setup.p1Kind = e.info.hmnKind;
        setup.p1Icon = e.info.hmnIcon;
        setup.cpuKind = e.info.cpuKind;
        setup.cpuIcon = e.info.cpuIcon;
        setup.stage = e.info.stage;
        // The character select's own bytes when the export found them, else
        // the match's.
        training::Looks looks;
        bool sel = e.info.hasSelect != 0;
        // gmSelCharData +0x05 holds the CSS costume slot index (gmModeMelee +0x06
        // when hasSelect is absent), NOT the already-mapped Fit*.pac colorFileNo.
        looks.p1ColorFile = sel ? e.info.hmnSelect[0] : e.info.hmnColor;
        looks.p1Color = sel ? e.info.hmnSelect[1] : e.info.hmnColor;
        looks.cpuColorFile = sel ? e.info.cpuSelect[0] : e.info.cpuColor;
        looks.cpuColor = sel ? e.info.cpuSelect[1] : e.info.cpuColor;
        looks.altStage = e.info.altStage;
        looks.hazardOff = e.info.hazardOff != 0 ? 1 : 0;
        memset(h, 0, sizeof(*h));
        for (u32 i = 0; i + 1 < sizeof(h->name) && e.file[i] != '\0'; i++)
        {
            h->name[i] = e.file[i];
        }
        h->size = e.fileSize;
        h->magic = storage::kHandoffMagic;
        const char* why = training::startMatch(setup, s_port, &looks);
        if (why != NULL)
        {
            h->magic = 0;
            say("Cannot start the match: %s", why);
            TM_LOG("browser: %s not started: %s\n", e.file, why);
            return false;
        }
        TM_LOG("browser: starting %s (kinds %u/%u, colours %u.%u/%u.%u, stage %u, hazOff %u)\n", e.file,
               setup.p1Kind, setup.cpuKind, looks.p1ColorFile, looks.p1Color, looks.cpuColorFile, looks.cpuColor,
               setup.stage, looks.hazardOff);
        starting = true;
        s_open = false;
        return true;
    }

    static bool s_startNow = false;

    static void verified(int result, int status)
    {
        Entry& e = s_entries[s_busyRow];
        int r = result == storage::kOk && s_temp != NULL
                    ? storage::checkRecordingHeader(s_temp, e.fileSize, true)
                    : storage::kCorrupt;
        storage::freeReadBuffer(s_temp, result, status);
        s_phase = s_next < s_count ? kHeaders : kIdle;
        if (r != storage::kOk)
        {
            e.status = kDamaged;
            say("Cannot load %s: the file is damaged.", e.file);
            TM_LOG("browser: %s failed its check: %s\n", e.file, storage::resultText(r));
            sound(game::kSoundError);
            return;
        }
        s_message = NULL;
        s_startNow = true;
    }

    // A: a confirm if the recording's load begins, an error if it cannot
    // (nothing listed, the card busy, a file this version cannot load).
    static void select()
    {
        if (s_count == 0 || s_phase == kVerify || s_phase == kDelete)
        {
            sound(game::kSoundError);
            return;
        }
        const Entry& e = s_entries[s_row];
        if (e.status == kUnread)
        {
#ifdef __MWERKS__
            s_message = btext(kBtStillReading);
#else
            s_message = "Still reading the card...";
#endif
            s_messageError = true;
            sound(game::kSoundError);
            return;
        }
        if (e.status >= kNewer && e.status <= kDamaged)
        {
#ifdef __MWERKS__
            s_message = btext(static_cast<u32>(kBtSelNewer + (e.status - kNewer)));
#else
            if (e.status == kNewer) s_message = "Made by a newer version: update the mod to load it.";
            else if (e.status == kOlder) s_message = "Made by an older version that cannot load it.";
            else s_message = "This file is damaged and cannot be loaded.";
#endif
            s_messageError = true;
        }
        if (e.status == kReady && s_phase == kHeaders && s_job.busy())
        {
#ifdef __MWERKS__
            s_message = btext(kBtStillReading);
#else
            s_message = "Still reading the card...";
#endif
            s_messageError = true;
        }
        else if (e.status == kReady)
        {
            startVerify(s_row);
        }
        if (s_message != NULL)
        {
            TM_LOG("browser: %s: %s\n", e.file, s_message);
        }
        sound(s_phase == kVerify ? game::kSoundConfirm : game::kSoundError);
    }

    // Explicit Delete Setup row (1st A tap arms 2-tap confirmation).
    static void askDelete()
    {
        if (s_count == 0 || s_phase == kVerify || s_phase == kDelete || s_job.busy())
        {
            sound(game::kSoundError);
            return;
        }
        int w = storage::writable();
        if (w != storage::kOk)
        {
            say("Cannot delete: %s.", storage::resultText(w));
            TM_LOG("browser: %s\n", s_message);
            sound(game::kSoundError);
            return;
        }
        s_deleteTarget = clampedDeleteTarget();
        s_confirm = true;
        s_message = NULL;
        sound(game::kSoundConfirm);
    }

    static void doDelete()
    {
        s_confirm = false;
        int target = clampedDeleteTarget();
        if (s_count == 0 || !s_job.remove(s_entries[target].file))
        {
            say("Cannot delete: %s.", "the card is busy");
            sound(game::kSoundError);
            return;
        }
        s_busyRow = target;
        s_phase = kDelete;
        sound(game::kSoundConfirm);
    }

    static void deleted(int result)
    {
        char name[storage::kNameMax];
        memcpy(name, s_entries[s_busyRow].file, sizeof(name));
        if (result != storage::kOk)
        {
            say("Could not delete %s.", name);
            TM_LOG("browser: delete %s failed\n", name);
            sound(game::kSoundError);
            s_phase = s_next < s_count ? kHeaders : kIdle;
            return;
        }
        for (int i = s_busyRow; i + 1 < s_count; i++)
        {
            memcpy(&s_entries[i], &s_entries[i + 1], sizeof(Entry));
        }
        s_count--;
        if (s_next > s_busyRow)
        {
            s_next--;
        }
        if (s_deleteTarget >= s_count)
        {
            s_deleteTarget = s_count > 0 ? s_count - 1 : 0;
        }
        int nRows = totalRows();
        if (s_row >= nRows)
        {
            s_row = nRows > 0 ? nRows - 1 : 0;
        }
        say("Deleted %s.", name, false);
        TM_LOG("browser: deleted %s\n", name);
        s_phase = s_next < s_count ? kHeaders : kIdle;
    }

    // ---- input ----

    static void moveTo(int row)
    {
        int nRows = totalRows();
        if (nRows == 0)
        {
            return;
        }
        row = row < 0 ? 0 : (row >= nRows ? nRows - 1 : row);
        if (row != s_row)
        {
            s_row = row;
            s_message = NULL;
            s_confirm = false;
            if (s_row < s_count)
            {
                s_deleteTarget = s_row;
                TM_LOG("browser: row %d %s\n", s_row, s_entries[s_row].file);
            }
            else
            {
                TM_LOG("browser: row %d Delete Setup\n", s_row);
            }
            sound(game::kSoundMove);
        }
    }

    static void stepDeleteTarget(int delta)
    {
        if (s_count <= 1)
        {
            return;
        }
        int cur = clampedDeleteTarget();
        int next = cur + delta;
        next = next < 0 ? 0 : (next >= s_count ? s_count - 1 : next);
        if (next != cur)
        {
            s_deleteTarget = next;
            s_confirm = false;
            s_message = NULL;
            TM_LOG("browser: delete target %d %s\n", s_deleteTarget, s_entries[s_deleteTarget].file);
            sound(game::kSoundMove);
        }
    }

    void setControllerType(u32 controllerType)
    {
        if (controllerType != s_controllerType)
        {
            s_controllerType = controllerType;
            }
    }

    bool pendingStart()
    {
        return s_open && s_startNow;
    }

    void step(int port, const Input& in, bool& starting)
    {
        s_port = port;
        setControllerType(in.controllerType);
        const game::PadMap& map = menuPadMap(in.controllerType);
        if (s_startNow)
        {
            s_startNow = false;
            startMatch(s_entries[s_busyRow], starting);
            return;
        }
        if (s_waitRelease)
        {
            bool still = in.held != 0 || in.stickX > kStickDeadZone || in.stickX < -kStickDeadZone
                         || in.stickY > kStickDeadZone || in.stickY < -kStickDeadZone;
            if (still)
            {
                return;
            }
            s_waitRelease = false;
        }
        const bool wasConfirm = s_confirm;
        if (wasConfirm)
        {
            if (in.pressed & map.confirm)
            {
                doDelete();
                return;
            }
            if (in.pressed & map.back)
            {
                s_confirm = false;
                sound(game::kSoundBack);
                return;
            }
        }
        bool up = (in.held & map.up) || in.stickY > kStickDeadZone;
        bool down = (in.held & map.down) || in.stickY < -kStickDeadZone;
        bool left = (in.held & game::kPadDLeft) != 0 || in.stickX < -kStickDeadZone;
        bool right = (in.held & game::kPadDRight) != 0 || in.stickX > kStickDeadZone;
        if (stepRepeat(s_repeat[0], up && !down))
        {
            moveTo(s_row - 1);
        }
        if (stepRepeat(s_repeat[1], down && !up))
        {
            moveTo(s_row + 1);
        }
        bool onDeleteRow = s_count > 0 && s_row == s_count;
        if (stepRepeat(s_repeat[2], onDeleteRow && left && !right))
        {
            stepDeleteTarget(-1);
        }
        if (stepRepeat(s_repeat[3], onDeleteRow && right && !left))
        {
            stepDeleteTarget(1);
        }
        if (wasConfirm)
        {
            return;
        }
        u32 prevMask = onDeleteRow ? (map.pagePrev & ~game::kPadDLeft) : map.pagePrev;
        u32 nextMask = onDeleteRow ? (map.pageNext & ~game::kPadDRight) : map.pageNext;
        if ((in.pressed & prevMask) && !(in.held & nextMask))
        {
            moveTo((s_row / kPageRows - 1) * kPageRows);
        }
        if ((in.pressed & nextMask) && !(in.held & prevMask))
        {
            int next = (s_row / kPageRows + 1) * kPageRows;
            if (next < totalRows())
            {
                moveTo(next);
            }
        }
        if (in.pressed & map.back)
        {
            if (s_phase != kVerify && s_phase != kDelete)
            {
                s_open = false;
                TM_LOG("browser: closed\n");
                sound(game::kSoundBack);
            }
            return;
        }
        if (in.pressed & map.confirm)
        {
            s_anim.hasCursor = 0;
            if (s_count > 0 && s_row == s_count)
            {
                askDelete();
            }
            else
            {
                select();
            }
        }
    }

    void update()
    {
        int result = storage::kOk;
        int status = 0;
        if (s_jobStale)
        {
            if (s_job.poll(result, status))
            {
                s_jobStale = false;
            }
            return;
        }
        if (s_phase == kIdle)
        {
            return;
        }
        if (!s_job.busy())
        {
            if (s_phase == kHeaders)
            {
                readNextHeader();
            }
            return;
        }
        if (!s_job.poll(result, status))
        {
            return;
        }
        if (s_phase == kHeaders)
        {
            headerRead(result, status);
        }
        else if (s_phase == kVerify)
        {
            verified(result, status);
        }
        else if (s_phase == kDelete)
        {
            deleted(result);
        }
    }

    // ---- drawing ----

    static void lengthText(char* out, u32 size, u32 frames)
    {
        snprintf(out, size, "%u.%u s", frames / 60, frames % 60 * 10 / 60);
    }

    static void slotsText(char* out, u32 size, u16 mask)
    {
        u32 at = 0;
        for (int i = 0; i < 12; )
        {
            if ((mask & static_cast<u16>(1u << i)) == 0u)
            {
                i++;
                continue;
            }
            int j = i;
            while (j + 1 < 12 && (mask & static_cast<u16>(1u << (j + 1))) != 0u)
            {
                j++;
            }
            if (at > 0 && at + 1 < size)
            {
                out[at++] = ' ';
            }
            int n = (j - i >= 2) ? snprintf(out + at, size - at, "%d-%d", i + 1, j + 1)
                                 : (j > i ? snprintf(out + at, size - at, "%d %d", i + 1, j + 1)
                                          : snprintf(out + at, size - at, "%d", i + 1));
            if (n > 0)
            {
                u32 adv = static_cast<u32>(n);
                at += adv < (size - at) ? adv : (size - at - 1);
            }
            i = j + 1;
        }
        if (at == 0 && size > 1)
        {
            out[at++] = '-';
        }
        out[at] = '\0';
    }

    static void title(char* out, u32 size, const Entry& e)
    {
        if (e.status != kReady)
        {
            snprintf(out, size, "%s", e.file);
            return;
        }
        bool custom = false;
        u32 i = 0;
        while (e.file[i] != '\0' && e.file[i] != '.' && i < sizeof(e.info.name))
        {
            if (e.file[i] != e.info.name[i])
            {
                custom = true;
                break;
            }
            i++;
        }
        if (!custom && i < sizeof(e.info.name) && e.info.name[i] != '\0')
        {
            custom = true;
        }
        if (custom)
        {
            u32 n = 0;
            while (n + 1 < size && e.file[n] != '\0' && e.file[n] != '.')
            {
                out[n] = e.file[n];
                n++;
            }
            out[n] = '\0';
            return;
        }
        snprintf(out, size, "%s vs %s", characterName(e.info.hmnKind), characterName(e.info.cpuKind));
    }

    static const float kBrowserBottom = 452.0f;
    static const float kBrowserFootTop = 413.0f; // 449 - kFibBandH (34) - kFibHair (2)

    static void descLineAt(float capTop, const char* text, gfx::Rgba color)
    {
        float scale = scaleForCap(kTypeMeta);
        drawFitText(cx(kFooterX), textYForCap(capTop, scale), text, color, scale, w(kFooterMaxW));
    }

    static void descLine(int line, const char* text, gfx::Rgba color, float dy)
    {
        descLineAt(kFooterCapTop + line * kFooterPitch + dy, text, color);
    }

    static void drawDescription(float dy)
    {
        static const gfx::Rgba kError = kLabErrorText;
        char line[80];
        if (s_confirm)
        {
            // High-contrast delete confirmation alert banner inside the description strip.
            float bL43 = kPanelLeft + kLabBorder + kFibGap;
            float bR43 = kPanelRight - kLabBorder - kFibGap;
            float by = kRowsBandBottom + dy + kFibTight;
            float bh = kBrowserFootTop - kRowsBandBottom - 2.0f * kFibTight;
            drawFrameBorder(bL43, bR43, by, by + bh, kFibHair, kLabBtnBTop);
            gfx::fillGradV(cx(bL43 + kFibHair), by + kFibHair, w(bR43 - bL43 - 2.0f * kFibHair),
                           bh - 2.0f * kFibHair, kLabAlertFillTop, kLabAlertFillBot);
            float linePitch = kFibPad + 2.0f;
            float line0Top = by + (bh - (linePitch + kTypeMeta)) * 0.5f;
            snprintf(line, sizeof(line), "Delete %s?", s_entries[clampedDeleteTarget()].file);
            descLineAt(line0Top, line, kLabFocusGold);
            descLineAt(line0Top + linePitch, btext(kBtCantUndo), kText);
            return;
        }
        if (s_phase == kDelete)
        {
            descLine(0, "Deleting...", kText, dy);
            return;
        }
        if (s_message != NULL)
        {
            static const gfx::Rgba kOk = 0x8DFF6EFF;
            descLine(0, s_message, s_phase == kVerify ? kText : (s_messageError ? kError : kOk), dy);
            return;
        }
        if (s_count == 0)
        {
            return;
        }
        if (s_row >= s_count)
        {
            descLine(0, btext(kBtDeleteDesc), kText, dy);
            snprintf(line, sizeof(line), "File %s", s_entries[clampedDeleteTarget()].file);
            descLine(1, line, kLabMutedText, dy);
            return;
        }
        const Entry& e = s_entries[s_row];
        if (e.status == kUnread)
        {
            descLine(0, "Reading...", kText, dy);
            return;
        }
        if (e.status >= kNewer && e.status <= kDamaged)
        {
            descLine(0, btext(static_cast<u32>(kBtDescNewer + (e.status - kNewer))), kError, dy);
        }
        else
        {
            const storage::RecordingInfo& i = e.info;
            snprintf(line, sizeof(line), btext(kBtCostumeFmt), characterName(i.hmnKind),
                     static_cast<unsigned>(i.hmnColor) + 1u, characterName(i.cpuKind),
                     static_cast<unsigned>(i.cpuColor) + 1u);
            descLine(0, line, kText, dy);
            char length[16];
            lengthText(length, sizeof(length), i.frames);
            int nDate = snprintf(line, sizeof(line), btext(kBtDateFmt), stageName(i.stage), i.year, i.month, i.day,
                                 i.hour, i.minute, length);
            if ((i.reserved[0] & storage::kRecordingInfoFlagReplayMoment) != 0 && nDate > 0
                && static_cast<u32>(nDate) + 20u < sizeof(line))
            {
                snprintf(line + nDate, sizeof(line) - static_cast<u32>(nDate), "%s", btext(kBtReplayTag));
            }
            descLine(1, line, kLabDescText, dy);
            u16 hMask = storage::recordingSlotMask(i.hmnSlots, i.hmnSlotsHi);
            u16 cMask = storage::recordingSlotMask(i.cpuSlots, i.cpuSlotsHi);
            u32 slotTotal = 0;
            for (int b = 0; b < 12; b++)
            {
                slotTotal += ((hMask >> b) & 1u) + ((cMask >> b) & 1u);
            }
            char hmn[24];
            char cpu[24];
            slotsText(hmn, sizeof(hmn), hMask);
            slotsText(cpu, sizeof(cpu), cMask);
            snprintf(line, sizeof(line), btext(kBtSlotsFmt), static_cast<unsigned>(slotTotal),
                     slotTotal == 1u ? "Slot" : "Slots", hmn, cpu);
            descLine(2, line, kLabDescText, dy);
        }
        snprintf(line, sizeof(line), "File %s", e.file);
        descLine(3, line, kLabMutedText, dy);
    }

    static void drawBrowserPanel(float dy, float alpha)
    {
        static const ModalFrame kFrame = {
            kPanelLeft, kPanelRight, kPanelTop, kBrowserBottom,
            kTitleBandBottom - kFibHair, kRowsBandBottom - kFibHair, kBrowserFootTop,
            278.0f, kLabModalBackdrop
        };
        drawModalFrame(kFrame, btext(kBtTitle), dy, alpha);
    }

    struct BrowserRowsCtx {
        float dy;
        float hlLeft43;
        float sxOff;
        float scale;
        float paneAlpha;
    };

    static void drawBrowserRowsText(int drawStart, int drawEnd, float drawScrollY, const float*, int passMode,
                                    float lensTop, float lensBot, void* rawCtx)
    {
        const BrowserRowsCtx& c = *static_cast<const BrowserRowsCtx*>(rawCtx);
        float capOffset = (kRowBoxH - kRowCap) * 0.5f;
        float boxRight = cx(kRowBoxRight + c.sxOff) - gw(4.0f);
        float nameX = cx(c.hlLeft43 + 26.0f);
        char text[48];
        for (int idx = drawStart; idx < drawEnd; idx++)
        {
            float rowY = kRowTop + static_cast<float>(idx) * kRowPitch - drawScrollY + c.dy;
            if (passMode == 2 && (rowY + kRowBoxH <= lensTop || rowY >= lensBot))
            {
                continue;
            }
            bool selected = passMode == 2 ? true : (passMode == 0 && idx == s_row);
            float y = textYForCap(rowY + capOffset, c.scale);
            if (idx >= s_count)
            {
                gfx::Rgba delColor = scaleAlpha(selected ? kLabGoldInk : kText, c.paneAlpha);
                gfx::Rgba valColor = scaleAlpha(selected ? kLabGoldInkMuted : (s_confirm ? kLabFocusGold : kLabMutedText),
                                                c.paneAlpha);
                char valBuf[56];
                if (s_confirm)
                {
                    snprintf(valBuf, sizeof(valBuf), "%s: Confirm", btnGlyphs(s_controllerType).ok);
                }
                else
                {
                    title(text, sizeof(text), s_entries[clampedDeleteTarget()]);
                    if (s_count > 1)
                    {
                        snprintf(valBuf, sizeof(valBuf), "< %.32s >", text);
                    }
                    else
                    {
                        snprintf(valBuf, sizeof(valBuf), "%.36s", text);
                    }
                }
                float maxRightW = w(230.0f);
                float valW = gfx::textWidth(valBuf, c.scale);
                float drawW = valW < maxRightW ? valW : maxRightW;
                drawFitText(boxRight - drawW, y, valBuf, valColor, c.scale, maxRightW);
                float room = boxRight - drawW - gw(9.0f) - nameX;
                if (room > 0.0f)
                {
                    drawFitText(nameX, y, btext(kBtDeleteRow), delColor, c.scale, room);
                }
                else
                {
                    gfx::text(nameX, y, btext(kBtDeleteRow), delColor, c.scale);
                }
                continue;
            }
            const Entry& e = s_entries[idx];
            title(text, sizeof(text), e);
            gfx::Rgba nameColor = scaleAlpha(selected ? (e.status == kReady ? kLabGoldInk : kLabGoldInkMuted)
                                                      : (e.status == kReady ? kText : kTextDisabled),
                                             c.paneAlpha);
            gfx::Rgba rightColor = scaleAlpha(selected ? kLabGoldInkMuted : kLabMutedText, c.paneAlpha);
            char name[sizeof(text)];
            snprintf(name, sizeof(name), "%s", text);
            const char* right = text;
            if (e.status == kReady)
            {
                // The date tells exports of the same pair apart.
                char length[16];
                lengthText(length, sizeof(length), e.info.frames);
                snprintf(text, sizeof(text), "%02u-%02u %02u:%02u   %s", e.info.month, e.info.day, e.info.hour,
                         e.info.minute, length);
            }
            else
            {
                right = e.status == kUnread ? ""
                                            : btext(static_cast<u32>(kBtRowNewer + (e.status >= kNewer && e.status <= kDamaged
                                                                                        ? (e.status - kNewer)
                                                                                        : 2)));
            }
            float rightW = gfx::textWidth(right, c.scale);
            gfx::text(boxRight - rightW, y, right, rightColor, c.scale);
            // Keep the matchup name clear of the cursor triangle and date/duration column.
            float room = boxRight - rightW - gw(9.0f) - nameX;
            if (room > 0.0f)
            {
                drawFitText(nameX, y, name, nameColor, c.scale, room);
            }
            else
            {
                gfx::text(nameX, y, name, nameColor, c.scale);
            }
        }
    }

    void draw()
    {
        float scale = rowScale();
        if (gfx::lineHeight(scale) <= 0.0f)
        {
            return;
        }
        float alpha = 1.0f;
        float dy = modalAnimStep(s_anim, alpha);
        float sxOff = 0.0f;
        float paneAlpha = 1.0f;
        stepPaneSlide(s_slideTick, 7, 1, sxOff, paneAlpha);
        drawBrowserPanel(dy, alpha);
        const float b = kLabBorder;
        const float inL43 = kPanelLeft + b;
        const float inR43 = kPanelRight - b;
        const float inTop = kPanelTop + dy + b;
        const float inBot = kBrowserBottom + dy - b;
        const float hdrBot = kTitleBandBottom + dy - kFibHair;
        const float hdrMid = (inTop + hdrBot) * 0.5f;

        int first = s_row / kPageRows * kPageRows;
        const float hlLeft43 = inL43 + kFibGap + sxOff;

        // Glossy shoulder pills + page readout in the header's right half (only when files exist).
        float pScale = scaleForCap(kTypeMeta);
        float pTextY = textYForCap(hdrMid - kTypeMeta * 0.5f, pScale);
        int nRows = totalRows();
        if (nRows > 0)
        {
            float pillW = gw(22.0f);
            float lPillX = cx(412.0f);
            float rPillX = cx(inR43 - kFibPad) - pillW;
            drawHeaderShoulderPills(lPillX, rPillX, hdrMid, pillW, 18.0f, s_controllerType);

            char page[20];
            int pages = (nRows + kPageRows - 1) / kPageRows;
            snprintf(page, sizeof(page), "Page %d/%d", s_row / kPageRows + 1, pages > 0 ? pages : 1);
            float pgW = gfx::textWidth(page, pScale);
            float slotCenter = (lPillX + pillW + rPillX) * 0.5f;
            gfx::text(slotCenter - pgW * 0.5f, pTextY, page, kLabDescText, pScale);
        }
        else
        {
            const char* emptyTag = "0 files";
            float ew = gfx::textWidth(emptyTag, pScale);
            gfx::text(cx(inR43 - kFibPad) - ew, pTextY, emptyTag, kLabMutedText, pScale);
        }

        static const SlideListGeom kListGeom = {
            kPageRows, kPanelLeft + kLabBorder + kFibGap, kScrollLeft - kFibTight, kRowTop, kRowBoxH, kRowPitch, 8.0f,
            kPanelLeft + kLabBorder, kTitleBandBottom, kScrollLeft - 2.0f, kRowsBandBottom - kFibHair, kScrollLeft
        };
        BrowserRowsCtx rowsCtx = {dy, hlLeft43, sxOff, scale, paneAlpha};
        SlideListDyn listDyn = {
            nRows, s_row, first, dy, sxOff, 0.0f, paneAlpha, 0.0f, 0, &s_anim
        };
        drawSlidingList(kListGeom, listDyn, drawBrowserRowsText, &rowsCtx);

        if (s_count == 0 && !s_confirm && s_phase != kDelete && s_message == NULL)
        {
            float listMidY = (kRowTop + kRowsBandBottom) * 0.5f + dy;
            float midX = cx((inL43 + inR43) * 0.5f);
            float maxW = w(inR43 - inL43 - 2.0f * kFibPad);
            float headScale = scaleForCap(kTypeBody);
            drawFitText(midX, textYForCap(listMidY - 24.0f, headScale), btext(kBtEmptyHead), kText, headScale, maxW,
                        true);
            drawFitText(midX, textYForCap(listMidY + 2.0f, pScale), btext(kBtEmptySub1), kLabDescText, pScale, maxW,
                        true);
            drawFitText(midX, textYForCap(listMidY + 18.0f, pScale), btext(kBtEmptySub2), kLabDescText, pScale, maxW,
                        true);
        }
        drawDescription(dy);

        // Glossy Brawl footer control badges matching mode_select.cpp & quick_setup.cpp (2-pass batched).
        float fy = kBrowserFootTop + dy + kFibHair + (inBot - (kBrowserFootTop + dy + kFibHair)) * 0.5f;
        float fx = cx(inL43 + kFibPad);
        BtnGlyphs g = btnGlyphs(s_controllerType);
        if (s_confirm)
        {
            const FooterBadgeItem foot[2] = {
                {g.ok, "Delete", kBtnB, kBadgeRound | kBadgeTightGap, kLabMutedText},
                {g.back, "Cancel", kBtnLight, kBadgeRound | kBadgeTightGap, kLabMutedText}
            };
            drawFooterBadges(fx, fy, 16.0f, foot, 2);
        }
        else if (s_count == 0)
        {
            const FooterBadgeItem foot[1] = {{g.back, "Back", kBtnB, kBadgeRound | kBadgeTightGap, kLabMutedText}};
            drawFooterBadges(fx, fy, 16.0f, foot, 1);
        }
        else
        {
            const bool onDelete = (s_row >= s_count);
            const FooterBadgeItem foot[3] = {
                {g.ok, onDelete ? "Delete" : "Load", kBtnA, kBadgeRound | kBadgeTightGap, kLabMutedText},
                {g.back, "Back", kBtnB, kBadgeRound | kBadgeTightGap, kLabMutedText},
                {g.pagePair, "Page", kBtnLight, kBadgeTightGap, kLabMutedText}
            };
            drawFooterBadges(fx, fy, 16.0f, foot, 3);
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // ---- open / close ----

    void open(int port, u32 controllerType)
    {
        s_open = true;
        s_port = port;
        s_controllerType = controllerType;
        s_confirm = false;
        s_message = NULL;
        s_messageError = false;
        s_waitRelease = true;
        s_startNow = false;
        s_busyRow = 0;
        s_repeat[0].held = s_repeat[1].held = s_repeat[2].held = s_repeat[3].held = 0;
        s_row = 0;
        s_deleteTarget = 0;
#ifdef __MWERKS__
        if (s_entries == NULL)
        {
            u32 bytes = static_cast<u32>(sizeof(Entry) * kMaxEntries);
            s_entries = reinterpret_cast<Entry*>(allocTemp(bytes));
            if (s_entries != NULL)
            {
                memset(s_entries, 0, bytes);
            }
        }
#endif
        modalAnimOpen(s_anim);
        s_slideTick = 0;
        if (s_phase == kIdle || s_phase == kHeaders)
        {
            if (s_job.busy())
            {
                int status = 0;
                int r = s_job.wait(kWaitMs, status);
                storage::freeReadBuffer(s_head, r, status);
                s_jobStale = r == storage::kBusy;
            }
            else
            {
                s_jobStale = false;
                storage::freeReadBuffer(s_head, storage::kOk, 0);
            }
            refresh();
        }
        TM_LOG("browser: opened for port %d\n", port + 1);
    }

    bool isOpen()
    {
        return s_open;
    }

    void attach()
    {
        s_open = false;
        s_controllerType = gfPadType::GCC;
        s_count = 0;
        s_deleteTarget = 0;
        s_phase = kIdle;
        s_jobStale = s_job.busy();
        s_head = NULL;
        s_temp = NULL;
        s_startNow = false;
        modalAnimReset(s_anim);
        s_slideTick = 0;
    }

    void detach()
    {
        if (s_job.busy())
        {
            int status = 0;
            int r = s_job.wait(kWaitMs, status);
            if (!s_jobStale)
            {
                if (s_phase == kHeaders)
                {
                    storage::freeReadBuffer(s_head, r, status);
                }
                else if (s_phase == kVerify)
                {
                    storage::freeReadBuffer(s_temp, r, status);
                }
            }
            s_jobStale = r == storage::kBusy;
        }
        else
        {
            s_jobStale = false;
        }
        storage::freeReadBuffer(s_head, storage::kOk, 0);
        freeTemp();
#ifdef __MWERKS__
        if (s_entries != NULL)
        {
            free(s_entries);
            s_entries = NULL;
        }
#endif
        s_count = 0;
        s_open = false;
        s_phase = kIdle;
    }
}
}
}
