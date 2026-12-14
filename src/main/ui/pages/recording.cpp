#include "main/extra.h"
#include "main/record/record.h"
#include "main/savestate/savestate.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

// Zero-Lockout Recording page: before positions are saved, 6 live rows stay
// directly operable (CPU Control works immediately; picking Record auto-saves
// current positions; Record on First Input defaults On). Once positions are
// saved, all 17 rows are active in Importance -> Frequency -> Mixups ->
// Maintenance order.
#define TM_REC_TOP_CHOICE(name, f, labels, count, def, onChange, enabled) \
    TM_ROW_CHOICE_P(TM_HALF(f), TM_FIELD(f), count, def, name, labels, onChange, enabled)
#define TM_REC_TOP_TOGGLE(name, f, def, enabled) \
    TM_ROW(::tm::ui::kKindToggle, TM_HALF(f), TM_FIELD(f), 0, 1, def, name, NULL, NULL, enabled)
#define TM_REC_CHOICE(name, f, labels, count, def, onChange, enabled)                                       \
    TM_ROW_CHOICE_P(TM_HALF(f) | ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(f), count, def, name, labels,    \
                    onChange, enabled)
#define TM_REC_TOGGLE(name, f, def, enabled)                                                                \
    TM_ROW(::tm::ui::kKindToggle, TM_HALF(f) | ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(f), 0, 1, def,     \
           name, NULL, NULL, enabled)
#define TM_REC_MENU(name, page, enabled) \
    TM_ROW(::tm::ui::kKindMenu, ::tm::ui::kFlagHideWhenDisabled, 0, 0, ::tm::ui::pages::page, 0, name, NULL, NULL, enabled)
#define TM_REC_FUNC(name, data, onSelect, enabled) \
    TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, name, data, onSelect, enabled)

namespace tm {
namespace ui {
namespace pages {
    enum {
        kAfterPlayStop = 0,
        kAfterPlayLoop = 1,
        kAfterPlayAutoRestore = 2,
        kAfterPlayRestoreOnCounter = 3,
        kAfterPlayCount = 4
    };

    static u8 deriveAfterPlayback()
    {
        const main::RecordingSettings& r = main::settings().recording;
        if (r.autoRestore == 2)
        {
            return kAfterPlayRestoreOnCounter;
        }
        if (r.autoRestore == 1)
        {
            return kAfterPlayAutoRestore;
        }
        return r.loop != 0 ? kAfterPlayLoop : kAfterPlayStop;
    }

    static bool afterPlaybackGate()
    {
        menuScratch()[kRecAfterPlayScratchOffset] = deriveAfterPlayback();
        const main::RecordingSettings& r = main::settings().recording;
        return record::loopRowsAvailable() && (r.hmnMode != 0 || r.cpuMode >= 2);
    }

    static void afterPlaybackChanged()
    {
        main::RecordingSettings& r = main::settings().recording;
        u8 v = menuScratch()[kRecAfterPlayScratchOffset];
        r.loop = (v == kAfterPlayLoop) ? 1 : 0;
        r.autoRestore = (v == kAfterPlayAutoRestore) ? 1 : ((v == kAfterPlayRestoreOnCounter) ? 2 : 0);
    }

    static bool hmnSlotRowGate()
    {
        menuScratch()[kRecHmnSlotScratchOffset] = record::slotStoredToUi(main::settings().recording.hmnSlot);
        return record::modeRowsAvailable() && main::settings().recording.hmnMode != 0;
    }

    static void hmnSlotChanged()
    {
        main::settings().recording.hmnSlot = record::slotUiToStored(menuScratch()[kRecHmnSlotScratchOffset]);
        record::slotChanged();
    }

    static bool cpuSlotRowGate()
    {
        menuScratch()[kRecCpuSlotScratchOffset] = record::slotStoredToUi(main::settings().recording.cpuSlot);
        return record::cpuRowsAvailable() && main::settings().recording.cpuMode >= 2;
    }

    static void cpuSlotChanged()
    {
        main::settings().recording.cpuSlot = record::slotUiToStored(menuScratch()[kRecCpuSlotScratchOffset]);
        record::slotChanged();
    }

    static bool hasAnyRecordingSlot()
    {
        return record::positionsSaved() && record::anySlotHasInputs();
    }

    static u8 takeoverStoredToUi(u8 stored)
    {
        // Stored: 0 = Player (default), 1 = CPU, 2 = Off -> UI: 0 = Off, 1 = Player, 2 = CPU.
        return stored == 0u ? 1u : (stored == 1u ? 2u : 0u);
    }

    static u8 takeoverUiToStored(u8 uiIdx)
    {
        return uiIdx == 1u ? 0u : (uiIdx == 2u ? 1u : 2u);
    }

    static bool takeoverRowGate()
    {
        menuScratch()[kRecTakeoverScratchOffset] = takeoverStoredToUi(main::settings().recording.takeover);
        return record::positionsSaved();
    }

    static void takeoverChanged()
    {
        main::settings().recording.takeover = takeoverUiToStored(menuScratch()[kRecTakeoverScratchOffset]);
    }

    static bool trimRowGate()
    {
        record::refreshTrimLabel();
        return record::trimRowAvailable();
    }

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kHmnMode) TM_L("Off") TM_L("Record") TM_L("Playback") TM_L("Re-Record") TM_LABELS_END
    TM_LABELS_BEGIN(kCpuMode) TM_L("Off") TM_L("Control") TM_L("Record") TM_L("Playback") TM_L("Re-Record") TM_LABELS_END
    TM_LABELS_BEGIN(kSlot)
        TM_L("Slot 1") TM_L("Slot 2") TM_L("Slot 3") TM_L("Slot 4") TM_L("Slot 5") TM_L("Slot 6")
        TM_L("Slot 7") TM_L("Slot 8") TM_L("Slot 9") TM_L("Slot 10") TM_L("Slot 11") TM_L("Slot 12")
        TM_L("Random Mix")
    TM_LABELS_END
    TM_LABELS_BEGIN(kMirrored) TM_L("Off") TM_L("On") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kCpuCounter) TM_L("Off") TM_L("After Playback") TM_L("On CPU Hit") TM_L("On P1 Hit") TM_L("On Any Hit") TM_LABELS_END
    TM_LABELS_BEGIN(kAfterPlayback) TM_L("Stop") TM_L("Loop") TM_L("Auto Restore") TM_L("Restore on Counter") TM_LABELS_END
    TM_LABELS_BEGIN(kTakeover) TM_L("Off") TM_L("Player") TM_L("CPU") TM_LABELS_END
    TM_LABELS_ASSERT(kHmnMode, 4, tm_rec_hmn_mode_match);
    TM_LABELS_ASSERT(kCpuMode, 5, tm_rec_cpu_mode_match);
    TM_LABELS_ASSERT(kSlot, 13, tm_rec_slot_match);
    TM_LABELS_ASSERT(kMirrored, 3, tm_rec_mirror_match);
    TM_LABELS_ASSERT(kCpuCounter, 5, tm_rec_ctr_match);
    TM_LABELS_ASSERT(kAfterPlayback, kAfterPlayCount, tm_rec_after_match);
    TM_LABELS_ASSERT(kTakeover, 3, tm_rec_take_match);
#endif

    static bool saveRow();

#ifndef __MWERKS__
    // Non-const so row 0 switches between Save Positions and Restore Positions.
    // Pre-save displays 4 live rows (0, 1, 3, 10) and unfolds P1/CPU Slot when active.
    static Option kRows[] = {
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Save Positions", NULL, record::saveOrRestore, saveRow),
        TM_REC_TOP_CHOICE("P1 Mode", recording.hmnMode, kHmnMode, 4, 0, record::hmnModeChanged, record::modeRowsAvailable),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, kRecHmnSlotScratchOffset, 13, 0,
                        "P1 Slot", kSlot, hmnSlotChanged, hmnSlotRowGate),
        TM_REC_TOP_CHOICE("CPU Mode", recording.cpuMode, kCpuMode, 5, 0, record::cpuModeChanged, record::cpuRowsAvailable),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, kRecCpuSlotScratchOffset, 13, 0,
                        "CPU Slot", kSlot, cpuSlotChanged, cpuSlotRowGate),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, kRecAfterPlayScratchOffset,
                        kAfterPlayCount, kAfterPlayStop, "After Playback", kAfterPlayback,
                        afterPlaybackChanged, afterPlaybackGate),
        TM_REC_CHOICE("Mirrored Playback", recording.mirrored, kMirrored, 3, 0, record::mirroredChanged,
                      record::mirrorRowAvailable),
        TM_REC_CHOICE("CPU Counter", recording.cpuCounter, kCpuCounter, 5, 1, NULL, record::cpuCounterRowAvailable),
        TM_REC_TOGGLE("Wait on Restore", recording.startPaused, 0, record::positionsSaved),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch | ::tm::ui::kFlagHideWhenDisabled, kRecTakeoverScratchOffset,
                        3, 1, "Cancel on Input", kTakeover, takeoverChanged, takeoverRowGate),
        TM_REC_TOP_TOGGLE("Record on First Input", recording.startOnFirstInput, 1, NULL),
        TM_REC_MENU("Random Slot Odds", P_SLOT_ODDS, hasAnyRecordingSlot),
        TM_REC_MENU("Slots", P_SLOTS, record::positionsSaved),
        TM_REC_FUNC("Export Recording", NULL, main::extraExportRecording, main::extraExportAvailable),
        TM_REC_FUNC("Re-Save Positions", record::g_resavePosLabel, record::resavePositionsPressed, record::positionsSaved),
        TM_REC_FUNC("Trim Recording", record::g_trimLabel, record::prunePositionsPressed, trimRowGate),
        TM_REC_FUNC("Delete Positions", record::g_deletePosLabel, record::deletePositionsPressed, record::positionsSaved)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) == kRecordingRowCount, recording_row_count);

    static bool saveRow()
    {
        kRows[0].name = record::positionsSaved() ? "Restore Positions" : "Save Positions";
        return true;
    }

    extern const Page kRecording = TM_PAGE("Recording", kRows);
#else
    static Option* s_recRows = NULL;

    static bool saveRow()
    {
        if (s_recRows != NULL && pageStringsReady())
        {
            s_recRows[0].name = pageStr(record::positionsSaved() ? kPs_rec_restore : kPs_rec_save);
        }
        return true;
    }

#define TM_PAGE_GEN_RECORDING
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_RECORDING

    void detachRecordingPage()
    {
        s_recRows = NULL;
    }
#endif
}
}
}

#undef TM_REC_TOP_CHOICE
#undef TM_REC_TOP_TOGGLE
#undef TM_REC_CHOICE
#undef TM_REC_TOGGLE
#undef TM_REC_MENU
#undef TM_REC_FUNC
