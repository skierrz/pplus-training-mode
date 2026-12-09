#include "main/record/record.h"
#include "main/savestate/settings.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
    // Unified Depth-1 Random Slot Odds page: Row 0 selects P1/CPU (auto-picked
    // on entry from Recording), Rows 1..12 bind directly to that side's slot
    // weights (showing only occupied slots), and Row 13 resets occupied slots
    // to equal shares.
#ifndef __MWERKS__
    static const char* const kPlayer[] = {"P1", "CPU"};
#endif

    static void chanceEdited()
    {
        int row = ui::activeRow();
        if (row >= 1 && row <= 12)
        {
            record::chanceChanged(main::settings().recording.manageSide, row - 1);
        }
    }

    static void chancesSideChanged()
    {
        syncSlotChancesSide();
    }

    static void equalizeOddsPressed()
    {
        record::equalizeChances(main::settings().recording.manageSide);
    }

    static bool hasTwoOrMoreManagedSlots()
    {
        u32 mask = record::occupiedSlotMask(main::settings().recording.manageSide);
        return record::popcount12(mask) >= 2;
    }

#define TM_HAS_FN(n)                                                               \
    static bool hasSlot##n()                                                       \
    {                                                                              \
        return record::slotHasInputs(main::settings().recording.manageSide, n);    \
    }
    TM_HAS_FN(0)
    TM_HAS_FN(1)
    TM_HAS_FN(2)
    TM_HAS_FN(3)
    TM_HAS_FN(4)
    TM_HAS_FN(5)
    TM_HAS_FN(6)
    TM_HAS_FN(7)
    TM_HAS_FN(8)
    TM_HAS_FN(9)
    TM_HAS_FN(10)
    TM_HAS_FN(11)
#undef TM_HAS_FN

    static void applySideOffsets(Option* rows)
    {
        if (rows == NULL)
        {
            return;
        }
        bool cpuSide = main::settings().recording.manageSide != 0;
        u16 baseOff = cpuSide ? TM_FIELD(recording.cpuChance[0]) : TM_FIELD(recording.hmnChance[0]);
        u16 extOff = cpuSide ? TM_FIELD(recording.cpuChanceExt[0]) : TM_FIELD(recording.hmnChanceExt[0]);
        for (int i = 0; i < 12; i++)
        {
            rows[1 + i].offset = i < 6 ? static_cast<u16>(baseOff + i) : static_cast<u16>(extOff + (i - 6));
        }
    }

    void autoSelectSlotChancesSide()
    {
        main::RecordingSettings& r = main::settings().recording;
        u32 hMask = record::occupiedSlotMask(record::kHmn);
        u32 cMask = record::occupiedSlotMask(record::kCpu);
        int hCnt = record::popcount12(hMask);
        int cCnt = record::popcount12(cMask);
        bool hRand = (r.hmnSlot == 0 && hCnt > 0);
        bool cRand = (r.cpuSlot == 0 && cCnt > 0);
        if (cRand && !hRand)
        {
            r.manageSide = 1;
        }
        else if (hRand && !cRand)
        {
            r.manageSide = 0;
        }
        else if (cCnt > hCnt)
        {
            r.manageSide = 1;
        }
        else if (hCnt > cCnt)
        {
            r.manageSide = 0;
        }
        syncSlotChancesSide();
    }

#ifndef __MWERKS__
#define TM_CHANCE(name, f, idx, n) \
    TM_ROW(::tm::ui::kKindInt, ::tm::ui::kFlagHideWhenDisabled, TM_FIELD(f[idx]), 0, 100, 0, name, "%d%%", chanceEdited, hasSlot##n)

    static Option kRows[] = {
        TM_CHOICE("Player", recording.manageSide, kPlayer, 0, chancesSideChanged),
        TM_CHANCE("Slot 1", recording.hmnChance, 0, 0),
        TM_CHANCE("Slot 2", recording.hmnChance, 1, 1),
        TM_CHANCE("Slot 3", recording.hmnChance, 2, 2),
        TM_CHANCE("Slot 4", recording.hmnChance, 3, 3),
        TM_CHANCE("Slot 5", recording.hmnChance, 4, 4),
        TM_CHANCE("Slot 6", recording.hmnChance, 5, 5),
        TM_CHANCE("Slot 7", recording.hmnChanceExt, 0, 6),
        TM_CHANCE("Slot 8", recording.hmnChanceExt, 1, 7),
        TM_CHANCE("Slot 9", recording.hmnChanceExt, 2, 8),
        TM_CHANCE("Slot 10", recording.hmnChanceExt, 3, 9),
        TM_CHANCE("Slot 11", recording.hmnChanceExt, 4, 10),
        TM_CHANCE("Slot 12", recording.hmnChanceExt, 5, 11),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Equalize Odds", NULL,
               equalizeOddsPressed, hasTwoOrMoreManagedSlots)
    };
#undef TM_CHANCE
    TM_STATIC_ASSERT(TM_COUNT(kRows) == kSlotChancesRowCount, slot_chances_row_count);

    void syncSlotChancesSide()
    {
        applySideOffsets(kRows);
    }

    extern const Page kSlotChances = TM_PAGE("Random Slot Odds", kRows);
#else
    static Option* s_slotChanceRows = NULL;

    void syncSlotChancesSide()
    {
        applySideOffsets(s_slotChanceRows);
    }

#define TM_PAGE_GEN_SLOT_CHANCES
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_SLOT_CHANCES

    void detachSlotChancesPage()
    {
        s_slotChanceRows = NULL;
    }
#endif
}
}
}
