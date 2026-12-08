#include "main/record/record.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
#ifndef __MWERKS__
    static const char* const kPlayer[] = {"P1", "CPU"};
    static const char* const kSlot[] = {
        "Slot 1", "Slot 2", "Slot 3", "Slot 4", "Slot 5", "Slot 6",
        "Slot 7", "Slot 8", "Slot 9", "Slot 10", "Slot 11", "Slot 12"
    };
#endif

    // Alter Inputs / Delete / Copy require a slot that holds recorded inputs.
    static bool hasInputs()
    {
        const main::RecordingSettings& r = main::settings().recording;
        return record::slotHasInputs(r.manageSide, r.manageSlot);
    }

    static bool canCopySlot()
    {
        const main::RecordingSettings& r = main::settings().recording;
        return hasInputs() && r.manageCopyTo != r.manageSlot;
    }

    static bool hasAnySlot(int side)
    {
        if (!record::positionsSaved())
        {
            return false;
        }
        for (int i = 0; i < 12; i++)
        {
            if (record::slotHasInputs(side, i))
            {
                return true;
            }
        }
        return false;
    }

    static bool hasAnyManagedSlot()
    {
        return hasAnySlot(main::settings().recording.manageSide);
    }

    static void manageSideChanged()
    {
        record::clearDeleteConfirm();
        syncSlotChancesSide();
    }

#ifndef __MWERKS__
    static const Option kRows[] = {
        TM_CHOICE("Player", recording.manageSide, kPlayer, 0, manageSideChanged),
        TM_CHOICE("Slot", recording.manageSlot, kSlot, 0, record::clearDeleteConfirm),
        TM_MENU_IF("Edit Frame Inputs", P_ALTER_INPUTS, hasInputs),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Delete Slot", record::g_deleteSlotLabel,
               record::deleteManagedSlotPressed, hasInputs),
        TM_ROW(::tm::ui::kKindChoice, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(recording.manageCopyTo), 0,
               TM_COUNT(kSlot) - 1, 0, "Copy Slot To", kSlot, NULL, hasInputs),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Copy Slot", NULL,
               record::copyManagedSlot, canCopySlot),
        TM_MENU_IF("Random Slot Odds", P_SLOT_CHANCES, hasAnyManagedSlot)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) == kSlotManagementRowCount, slot_management_row_count);

    extern const Page kSlotManagement = TM_PAGE("Recording Slots", kRows);
#else
#define TM_PAGE_GEN_SLOT_MANAGEMENT
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_SLOT_MANAGEMENT
#endif
}
}
}
