#include "main/record/record.h"

#include <OS/OSTime.h>
#include <gf/gf_application.h>
#include <gf/gf_pad_status.h>
#include <gf/gf_pad_system.h>
#include <gm/gm_global.h>
#include <so/so_module_accesser.h>
#include <cstdio>
#include <string.h>

#include "main/cpu/driver.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/options.h"
#include "main/cpu/view.h"
#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/match.h"
#include "main/game/pad_inmatch.h"
#include "main/game/training_controller.h"
#include "main/lab.h"
#include "main/record/hud.h"
#include "main/record/slots.h"
#include "main/record/start_input.h"
#include "main/record/start_state.h"
#include "main/savestate/savestate.h"
#include "main/savestate/snapshot.h"
#include "main/settings.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/game/pad_bits.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/perf.h"
#include "shared/telemetry.h"

#include "main/record/record_internal.h"

namespace tm {
namespace record {
    using main::settings;
    using namespace rec_detail;

    // ---- menu actions ----

    bool positionsSaved()
    {
        return s_start != NULL && s_start->saved();
    }

    void rec_detail::clearSlots()
    {
        for (int side = 0; side < kSides; side++)
        {
            for (int i = 0; i < kSlotCount; i++)
            {
                Slot* s = slotAt(side, i);
                if (s != NULL)
                {
                    slotClear(*s);
                }
            }
        }
    }

    static bool savePositions(int kind)
    {
        clearFaAnchor(true);
        s_storageWanted = true;
        if (!storageReady() && !storageAllocate())
        {
            message("No room for the recording in memory.");
            return false;
        }
        // The lite state is taken now (the menu's rows follow it at once);
        // the savestate at the next top of the main loop that allows one,
        // with the game held in between.
        Players who;
        who.hmn = s_side[kHmn].player;
        who.cpu = s_side[kCpu].player;
        const char* why = NULL;
        if (who.hmn < 0 || who.cpu < 0)
        {
            why = "both fighters must be in the match";
        }
        if (why != NULL || !s_start->save(who, why))
        {
            message(why);
            return false;
        }
        s_savePending = kind;
        TM_LOG("record: positions to save (%d)\n", kind);
        return true;
    }

    void saveOrRestore()
    {
        if (positionsSaved())
        {
            s_checkpointActive = false;
            requestRestore("Restore Positions");
            return;
        }
        savePositions(kSaveNew);
    }

    void resavePositions()
    {
        if (positionsSaved())
        {
            savePositions(kSaveAgain);
        }
    }

    void prunePositions()
    {
        if (positionsSaved())
        {
            savePositions(kSavePrune);
        }
    }

    void rec_detail::resetRows()
    {
        main::RecordingSettings& r = settings().recording;
        r.hmnMode = 0;
        r.cpuMode = 0;
        r.hmnSlot = 1;
        r.cpuSlot = 1;
        r.mirrored = kMirrorOff;
        for (int i = 0; i < 6; i++)
        {
            r.hmnChance[i] = 0;
            r.cpuChance[i] = 0;
            r.hmnChanceExt[i] = 0;
            r.cpuChanceExt[i] = 0;
        }
        s_hadInputs[kHmn] = 0;
        s_hadInputs[kCpu] = 0;
    }

    char g_deletePosLabel[12];
    char g_deleteSlotLabel[12];
    char g_resavePosLabel[12];
    char g_copySlotLabel[16];
    char g_trimLabel[16];
    static bool s_trimConfirm = false;

    void clearDeleteConfirm()
    {
        g_deletePosLabel[0] = '\0';
        g_deleteSlotLabel[0] = '\0';
        g_resavePosLabel[0] = '\0';
        g_copySlotLabel[0] = '\0';
        s_trimConfirm = false;
        refreshTrimLabel();
    }

    void refreshTrimLabel()
    {
        if (s_trimConfirm)
        {
            strcpy(g_trimLabel, "A: Confirm");
            return;
        }
        if (positionsSaved() && s_t > 0)
        {
            u32 f = s_t > 9999u ? 9999u : s_t;
            snprintf(g_trimLabel, sizeof(g_trimLabel), "Cut 0-%uf", static_cast<unsigned>(f));
            return;
        }
        g_trimLabel[0] = '\0';
    }

    void resavePositionsPressed()
    {
        if (!positionsSaved())
        {
            return;
        }
        if (anySlotHasInputs() && g_resavePosLabel[0] == '\0')
        {
            strcpy(g_resavePosLabel, "A: Confirm");
            return;
        }
        g_resavePosLabel[0] = '\0';
        resavePositions();
    }

    void prunePositionsPressed()
    {
        if (!trimRowAvailable())
        {
            return;
        }
        if (!s_trimConfirm)
        {
            s_trimConfirm = true;
            refreshTrimLabel();
            return;
        }
        s_trimConfirm = false;
        refreshTrimLabel();
        prunePositions();
    }

    void deletePositionsPressed()
    {
        if (g_deletePosLabel[0] == '\0')
        {
            strcpy(g_deletePosLabel, "A: Confirm");
            return;
        }
        g_deletePosLabel[0] = '\0';
        deletePositions();
    }

    void deletePositions()
    {
        clearFaAnchor(true);
        clearDeleteConfirm();
        if (s_start != NULL)
        {
            s_start->clear();
        }
        savestate::dropRecordingState();
        s_exact = false;
        s_savePending = kSaveNone;
        s_checkpointActive = false;
        clearQuickMarks();
        clearSlots();
        resetRows();
        resetRun();
        s_restorePending = false;
        s_holding = false;
        s_mirrored = false;
        if (!s_faAnchor && !s_faAnchorPending && !s_import.pending)
        {
            s_storageWanted = false;
            s_storageTries = 0;
            storageFree();
        }
        TM_LOG("record: positions deleted\n");
    }

    static void clampRecordSlot(int side)
    {
        main::RecordingSettings& r = settings().recording;
        u8& sl = side == kHmn ? r.hmnSlot : r.cpuSlot;
        if (sl == 0)
        {
            sl = 1;
        }
    }

    // Mode changes: picking Record before saving positions auto-saves current
    // positions immediately (Zero-Lockout); recording never targets Random
    // (keeps Loop/Auto Restore/Mirrored intact for Playback while ignoring them
    // during recording); Playback snaps off empty slots to the first occupied
    // slot and restores saved positions cleanly.
    static void modeChanged(int side)
    {
        main::RecordingSettings& r = settings().recording;
        int m = sideMode(side);
        s_checkpointActive = false;
        if (side == kCpu && m != kModeOff && controlledByActive())
        {
            s_side[kCpu].refused = 4;
            message("CPU Mode is off while Human Controls CPU is on.");
            TM_LOG("record: CPU mode %d\n", m);
            return;
        }
        if (recordingMode(m) && !positionsSaved())
        {
            if (!savePositions(kSaveNew))
            {
                if (side == kHmn)
                {
                    r.hmnMode = 0;
                }
                else
                {
                    r.cpuMode = 0;
                }
                return;
            }
        }
        if (recordingMode(m))
        {
            clampRecordSlot(side);
            s_mirrored = false;
            resolveSlots();
        }
        else if (m == kModePlayback && positionsSaved())
        {
            u32 mask = occupiedSlotMask(side);
            if (mask != 0u)
            {
                u8& sl = side == kHmn ? r.hmnSlot : r.cpuSlot;
                bool badRandom = (sl == 0 && popcount12(mask) < 2);
                bool emptySlot = (sl >= 1 && sl <= 12 && (mask & (1u << (sl - 1))) == 0u);
                if (badRandom || emptySlot)
                {
                    sl = firstOccupiedSlotStored(mask);
                }
                resolveSlots();
            }
        }
        s_side[side].cancelled = false;
        s_side[side].takenOver = false;
        s_side[side].counter = false;
        armRecordingIfNeeded();
        bool activePlay = hasActivePlayback(playingMode(mode(kHmn)), s_side[kHmn].cancelled,
                                            playingMode(mode(kCpu)), s_side[kCpu].cancelled);
        if (s_recArmed && !activePlay)
        {
            s_t = 0;
        }
        TM_LOG("record: %s mode %d\n", side == kHmn ? "HMN" : "CPU", m);
        if (playingMode(m) || (s_detached && m != kModeOff && m != kModeControl))
        {
            requestRestore("mode");
        }
    }

    void hmnModeChanged()
    {
        modeChanged(kHmn);
    }

    void cpuModeChanged()
    {
        modeChanged(kCpu);
    }

    void reconcileController()
    {
        if (!s_active)
        {
            return;
        }
        syncController(false);
        updateTest();
    }

    // Called from extra/fighter_swap.cpp before triggering a mid-match swap.
#pragma force_active on
    void prepareSwap()
    {
        if (!s_active)
        {
            return;
        }
        deletePositions();
        releaseAllSides(1);
        s_swapPad = false;
        s_hmnNeutral = false;
        s_import.pending = false;
        s_rewind = kRewindNone;
        s_message = NULL;
        s_messageTimer = 0;
        updateTest();
    }
#pragma force_active reset

    void slotChanged()
    {
        s_checkpointActive = false;
        for (int side = 0; side < kSides; side++)
        {
            if (recordingMode(sideMode(side)))
            {
                clampRecordSlot(side);
            }
        }
        resolveSlots();
        requestRestore("slot");
    }

    void mirroredChanged()
    {
        s_checkpointActive = false;
        requestRestore("mirrored playback");
    }

    bool modeRowsAvailable()
    {
        return true;
    }

    bool cpuRowsAvailable()
    {
        return settings().cpu.options.control == cpu::kControlLab;
    }

    bool cpuCounterRowAvailable()
    {
        return positionsSaved() && settings().cpu.options.control == cpu::kControlLab;
    }

    bool loopRowsAvailable()
    {
        return positionsSaved() && !recordingMode(sideMode(kHmn)) && !recordingMode(sideMode(kCpu));
    }

    bool recordingModeActive()
    {
        return positionsSaved() && (recordingMode(sideMode(kHmn)) || recordingMode(sideMode(kCpu)));
    }

    bool mirrorRowAvailable()
    {
        return loopRowsAvailable() && (playingMode(sideMode(kHmn)) || playingMode(sideMode(kCpu)));
    }

    bool trimRowAvailable()
    {
        return positionsSaved() && s_t > 0;
    }

    bool anySlotHasInputs()
    {
        return (occupiedSlotMask(kHmn) | occupiedSlotMask(kCpu)) != 0u;
    }

    bool slotHasInputs(int side, int slot)
    {
        Slot* s = slotAt(side, slot);
        return s != NULL && !slotEmpty(*s);
    }

    void chanceChanged(int side, int slot)
    {
        u32 has = slotMask(side);
        s_hadInputs[side] = has;
        u8 chance[kSlotCount];
        loadChances(side, chance);
        main::rebalanceWeights(chance, kSlotCount, has, slot);
        storeChances(side, chance);
    }

    void equalizeChances(int side)
    {
        if (side < 0 || side >= kSides)
        {
            return;
        }
        u32 has = slotMask(side);
        s_hadInputs[side] = has;
        u8 chance[kSlotCount];
        memset(chance, 0, sizeof(chance));
        main::rebalanceWeights(chance, kSlotCount, has, -1);
        storeChances(side, chance);
    }

    void copyManagedSlotPressed()
    {
        const main::RecordingSettings& r = settings().recording;
        if (slotHasInputs(r.manageSide, r.manageCopyTo) && g_copySlotLabel[0] == '\0')
        {
            strcpy(g_copySlotLabel, "A: Overwrite");
            return;
        }
        g_copySlotLabel[0] = '\0';
        copyManagedSlot();
    }

    void deleteManagedSlotPressed()
    {
        if (g_deleteSlotLabel[0] == '\0')
        {
            strcpy(g_deleteSlotLabel, "A: Confirm");
            return;
        }
        g_deleteSlotLabel[0] = '\0';
        deleteManagedSlot();
    }

    void deleteManagedSlot()
    {
        g_deleteSlotLabel[0] = '\0';
        const main::RecordingSettings& r = settings().recording;
        Slot* s = slotAt(r.manageSide, r.manageSlot);
        if (s != NULL)
        {
            slotClear(*s);
            updateChances();
            TM_LOG("record: %s slot %d deleted\n", r.manageSide == kHmn ? "HMN" : "CPU", r.manageSlot + 1);
        }
    }

    void copyManagedSlot()
    {
        const main::RecordingSettings& r = settings().recording;
        Slot* from = slotAt(r.manageSide, r.manageSlot);
        Slot* to = slotAt(r.manageSide, r.manageCopyTo);
        if (from != NULL && to != NULL)
        {
            slotCopy(*to, *from);
            updateChances();
            TM_LOG("record: %s slot %d copied to slot %d\n", r.manageSide == kHmn ? "HMN" : "CPU", r.manageSlot + 1,
                   r.manageCopyTo + 1);
        }
    }

    // Only the extra module calls it: kept from the linker's stripping.
#pragma force_active on
    void showMessage(const char* text)
    {
        message(text);
    }
#pragma force_active reset

}
}
