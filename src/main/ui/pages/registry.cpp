#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"
#ifdef __MWERKS__
#include "shared/game/heap.h"
#include "shared/log.h"
#endif

namespace tm {
namespace ui {
namespace pages {
    bool never()
    {
        return false;
    }

    TM_STATIC_ASSERT(
        kCpuAllRowCount + kOverlayRowCount + kInfoRowCount + kStageCastRowCount
            + kScenariosRowCount + kDisplayRowCount + kOsdMenuRowCount + kComboTrainerRowCount
            + kTechOptionsRowCount + kRecordingRowCount + kGeneralRowCount + kControlsRowCount
            + kThemeRowCount + kAlterInputsRowCount + kSlotManagementRowCount + kSlotChancesRowCount
            + kAdvCounterRowCount + kLedgedashHudRowCount + kOlimarRowCount
            == kDynRowTotal,
        tm_dyn_row_total_matches_page_sum);

#ifdef __MWERKS__
    Option* fillPageRows(Page& page, Option* buf, int count, const RowSpec* specs, u16 namesOff,
                         const u16* strOffs, const void* const* extraData,
                         void (*const* cbTbl)(), bool (*const* gateTbl)())
    {
        const char* nm = pageStr(namesOff);
        for (int i = 0; i < count; i++)
        {
            const RowSpec& sp = specs[i];
            Option& o = buf[i];
            o.kind = sp.kind;
            o.flags = sp.flags;
            o.offset = sp.off;
            o.min = static_cast<u8>(sp.lo);
            o.def = sp.def;
            o.max = sp.hi;
            o.name = nm;
            if (sp.dataIdx == 0xFF)
            {
                o.data = NULL;
            }
            else if (sp.dataIdx >= 0xF0)
            {
                o.data = extraData != NULL ? extraData[sp.dataIdx - 0xF0] : NULL;
            }
            else
            {
                o.data = strOffs != NULL ? pageStr(strOffs[sp.dataIdx]) : NULL;
            }
            o.onChange = (sp.cbIdx == 0 || cbTbl == NULL) ? NULL : cbTbl[sp.cbIdx];
            o.enabled = (sp.gateIdx == 0 || gateTbl == NULL) ? NULL : gateTbl[sp.gateIdx];
            while (*nm++ != '\0') {}
        }
        page.options = buf;
        page.count = static_cast<u8>(count);
        return buf + count;
    }

    static Option* s_dynRows = NULL;

    void pagesAttach()
    {
        pageStringsAttach();
        if (!pageStringsReady())
        {
            pagesDetach();
            return;
        }
        if (s_dynRows == NULL)
        {
            s_dynRows = static_cast<Option*>(game::allocNetworkZero(static_cast<u32>(sizeof(Option) * kDynRowTotal)));
        }
        if (s_dynRows == NULL)
        {
            pagesDetach();
            return;
        }
        const char* title = pageStr(kPs_page_titles);
        for (int i = 0; i < P_COUNT; i++)
        {
            if (i != P_FIGHTER_SWAP)
            {
                const_cast<Page*>(kPages[i])->title = title;
            }
            while (*title++ != '\0') {}
        }
        Option* p = s_dynRows;
        p = initCpuPages(p);
        p = initAdvancedCounterPage(p);
        p = initOverlayPages(p);
        p = initInfoPages(p);
        p = initStageCastPage(p);
        p = initScenariosPage(p);
        p = initDisplayPages(p);
        p = initOsdMenuPage(p);
        p = initComboTrainerPages(p);
        p = initTechOptionsPage(p);
        p = initRecordingPage(p);
        p = initGeneralPage(p);
        p = initControlsPage(p);
        p = initThemePage(p);
        p = initAlterInputsPage(p);
        p = initSlotManagementPage(p);
        p = initSlotChancesPages(p);
        p = initLedgedashHudPage(p);
        p = initOlimarPage(p);
        if (p != s_dynRows + kDynRowTotal)
        {
            TM_LOG("pages: row slice mismatch (%d vs %d)\n", static_cast<int>(p - s_dynRows), kDynRowTotal);
            pagesDetach();
            return;
        }
    }

    void pagesDetach()
    {
        detachCpuPages();
        detachStageCastPage();
        detachRecordingPage();
        detachAlterInputsPage();
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_dynRows));
        pageStringsDetach();
        for (int i = 0; i < P_COUNT; i++)
        {
            if (i != P_FIGHTER_SWAP)
            {
                Page* pg = const_cast<Page*>(kPages[i]);
                pg->title = pageStr(0);
                pg->options = NULL;
                pg->count = 0;
            }
        }
    }
#endif

    // Indexed by PageId.
    extern const Page* const kPages[P_COUNT] = {
        &kGeneral,      &kScenarios,    &kCpuOptions,     &kRecording,   &kDisplayOptions, &kOsdMenu,
        &kStageCast,    &kControls,     &kDebug,          &kComboTrainer, &kComboMeters,   &kTechOptions,
        &kAdvancedCounter, &kSlotManagement, &kAlterInputs, &kHmnChances, &kCpuChances,    &kHmnOverlays,
        &kCpuOverlays,  &kHmnInfo,      &kCpuInfo,        &kLedgedashHud, &kFighterSwap, &kTheme,
        &kReversalSlots, &kCpuDi,       &kCpuCounters,    &kCpuDefense,  &kCounterPool, &kOlimar,
        &kOsdIndividual, &kTechWeights, &kRecManage,      &kCollision,   &kHudOverlays, &kResetData
    };
}
}
}
