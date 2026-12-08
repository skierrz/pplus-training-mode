#include "main/extra.h"
#include "main/record/record.h"
#include "main/savestate/savestate.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

// Conditional availability: core top-level Recording rows remain visible
// greyed-out beneath Save Positions until positions are saved so players can
// discover the workflow; CPU rows require CPU Control: Lab; After Playback
// disables while recording.
#define TM_REC_TOP_CHOICE(name, f, labels, count, def, onChange, enabled) \
    TM_ROW_CHOICE_P(TM_HALF(f), TM_FIELD(f), count, def, name, labels, onChange, enabled)
#define TM_REC_TOP_TOGGLE(name, f, def, enabled) \
    TM_ROW(::tm::ui::kKindToggle, TM_HALF(f), TM_FIELD(f), 0, 1, def, name, NULL, NULL, enabled)
#define TM_REC_TOP_MENU(name, page, enabled) \
    TM_ROW(::tm::ui::kKindMenu, 0, 0, 0, ::tm::ui::pages::page, 0, name, NULL, NULL, enabled)
#define TM_REC_CHOICE(name, f, labels, count, def, onChange, enabled)                                       \
    TM_ROW_CHOICE_P(TM_HALF(f) | ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(f), count, def, name, labels,    \
                    onChange, enabled)
#define TM_REC_TOGGLE(name, f, def, enabled)                                                                \
    TM_ROW(::tm::ui::kKindToggle, TM_HALF(f) | ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(f), 0, 1, def,     \
           name, NULL, NULL, enabled)
#define TM_REC_FUNC(name, onSelect, enabled) \
    TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, name, NULL, onSelect, enabled)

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
        return record::loopRowsAvailable();
    }

    static void afterPlaybackChanged()
    {
        main::RecordingSettings& r = main::settings().recording;
        u8 v = menuScratch()[kRecAfterPlayScratchOffset];
        r.loop = (v == kAfterPlayLoop) ? 1 : 0;
        r.autoRestore = (v == kAfterPlayAutoRestore) ? 1 : ((v == kAfterPlayRestoreOnCounter) ? 2 : 0);
    }

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kHmnMode) TM_L("Off") TM_L("Record") TM_L("Playback") TM_L("Re-Record") TM_LABELS_END
    TM_LABELS_BEGIN(kCpuMode) TM_L("Off") TM_L("Control") TM_L("Record") TM_L("Playback") TM_L("Re-Record") TM_LABELS_END
    TM_LABELS_BEGIN(kSlot)
        TM_L("Random") TM_L("Slot 1") TM_L("Slot 2") TM_L("Slot 3") TM_L("Slot 4") TM_L("Slot 5") TM_L("Slot 6")
        TM_L("Slot 7") TM_L("Slot 8") TM_L("Slot 9") TM_L("Slot 10") TM_L("Slot 11") TM_L("Slot 12")
    TM_LABELS_END
    TM_LABELS_BEGIN(kMirrored) TM_L("Off") TM_L("On") TM_L("Random") TM_LABELS_END
    TM_LABELS_BEGIN(kCpuCounter) TM_L("Off") TM_L("After Playback") TM_L("On CPU Hit") TM_L("On P1 Hit") TM_L("On Any Hit") TM_LABELS_END
    TM_LABELS_BEGIN(kAfterPlayback) TM_L("Stop") TM_L("Loop") TM_L("Auto Restore") TM_L("Restore on Counter") TM_LABELS_END
    TM_LABELS_BEGIN(kTakeover) TM_L("P1") TM_L("CPU") TM_L("None") TM_LABELS_END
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
    // Playback & position tools fold inline behind record::positionsSaved so the
    // page stays compact before saving and 1-click complete afterward.
    static Option kRows[] = {
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Save Positions", NULL, record::saveOrRestore, saveRow),
        TM_REC_TOP_CHOICE("P1 Mode", recording.hmnMode, kHmnMode, 4, 0, record::hmnModeChanged, record::modeRowsAvailable),
        TM_REC_TOP_CHOICE("P1 Record Slot", recording.hmnSlot, kSlot, 13, 1, record::slotChanged, record::modeRowsAvailable),
        TM_REC_TOP_CHOICE("CPU Mode", recording.cpuMode, kCpuMode, 5, 0, record::cpuModeChanged, record::cpuRowsAvailable),
        TM_REC_TOP_CHOICE("CPU Record Slot", recording.cpuSlot, kSlot, 13, 1, record::slotChanged, record::cpuRowsAvailable),
        TM_ROW_CHOICE_P(::tm::ui::kFlagScratch, kRecAfterPlayScratchOffset, kAfterPlayCount, kAfterPlayStop,
                        "After Playback", kAfterPlayback, afterPlaybackChanged, afterPlaybackGate),
        TM_REC_TOP_MENU("Recording Slots", P_SLOTS, record::positionsSaved),
        TM_REC_CHOICE("Mirrored Playback", recording.mirrored, kMirrored, 3, 0, record::mirroredChanged,
                      record::mirrorRowAvailable),
        TM_REC_CHOICE("CPU Counter", recording.cpuCounter, kCpuCounter, 5, 1, NULL, record::cpuRowsAvailable),
        TM_REC_TOGGLE("Wait on Restore", recording.startPaused, 0, record::positionsSaved),
        TM_REC_CHOICE("Playback Takeover", recording.takeover, kTakeover, 3, 0, NULL, record::positionsSaved),
        TM_REC_TOGGLE("Record on First Input", recording.startOnFirstInput, 0, record::recordingModeActive),
        TM_REC_FUNC("Re-Save Positions", record::resavePositions, record::positionsSaved),
        TM_REC_FUNC("Trim Recording", record::prunePositions, record::positionsSaved),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Delete Positions",
               record::g_deletePosLabel, record::deletePositionsPressed, record::positionsSaved),
        TM_REC_FUNC("Export Recording", main::extraExportRecording, main::extraExportAvailable)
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
#undef TM_REC_TOP_MENU
#undef TM_REC_CHOICE
#undef TM_REC_TOGGLE
#undef TM_REC_FUNC
