#include "main/ui/pages/olimar.h"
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
            + kScenariosRowCount + kDisplayRowCount + kOsdMenuRowCount
            + kTechOptionsRowCount + kRecordingRowCount + kGeneralRowCount + kControlsRowCount
            + kFrameEditorRowCount + kRecordingSlotsRowCount + kSlotOddsRowCount
            + kAdvCounterRowCount + kOlimarRowCount
            == kDynRowTotal,
        tm_dyn_row_total_matches_page_sum);

#ifdef __MWERKS__
    static const char* s_pageStrBuf = NULL;
    static u32 s_pageStrLen = 0u;
    static Option* s_dynRows = NULL;
    static Option* s_scenRows = NULL;
    static Option* s_labRows = NULL;
    static void (*s_labPageSync)(u32) = NULL;

#pragma force_active on
    extern Page kScenarios = {NULL, NULL, 0, {0, 0, 0}};
    extern Page kOlimar = {NULL, NULL, 0, {0, 0, 0}};
    extern Page kRecording = {NULL, NULL, 0, {0, 0, 0}};
    extern Page kRecordingSlots = {NULL, NULL, 0, {0, 0, 0}};
    extern Page kFrameEditor = {NULL, NULL, 0, {0, 0, 0}};
    extern Page kSlotOdds = {NULL, NULL, 0, {0, 0, 0}};

    bool pageStringsReady()
    {
        return s_pageStrBuf != NULL;
    }

    const char* pageStr(u16 offset)
    {
        static const char kEmpty[1] = {0};
        return (s_pageStrBuf != NULL && static_cast<u32>(offset) < s_pageStrLen) ? (s_pageStrBuf + offset) : kEmpty;
    }

    Option* extra2ScenRowsBase()
    {
        return s_scenRows;
    }

    Option* extra2LabRowsBase()
    {
        return s_labRows;
    }

    void setLabPageSync(void (*fn)(u32))
    {
        s_labPageSync = fn;
    }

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
            if (s_pageStrBuf != NULL)
            {
                while (*nm++ != '\0') {}
            }
        }
        page.options = buf;
        page.count = static_cast<u8>(count);
        return buf + count;
    }
#pragma force_active reset

    void syncLabPage(u32 op)
    {
        if (s_labPageSync != NULL)
        {
            s_labPageSync(op);
        }
    }

    static bool bindAllPages()
    {
        if (s_dynRows == NULL)
        {
            return false;
        }
        const char* title = pageStr(kPs_page_titles);
        for (int i = 0; i < P_COUNT; i++)
        {
            if (i != P_FIGHTER_SWAP)
            {
                const_cast<Page*>(kPages[i])->title = title;
            }
            if (s_pageStrBuf != NULL)
            {
                while (*title++ != '\0') {}
            }
        }
        Option* p = s_dynRows;
        p = initCpuPages(p);
        p = initAdvancedCounterPage(p);
        p = initOverlayPages(p);
        p = initInfoPages(p);
        p = initStageCastPage(p);
        s_scenRows = p;
        p += kScenariosRowCount;
        p = initDisplayPages(p);
        p = initOsdMenuPage(p);
        p = initTechOptionsPage(p);
        p = initGeneralPage(p);
        p = initControlsPage(p);
        s_labRows = p;
        p += kRecordingRowCount + kFrameEditorRowCount + kRecordingSlotsRowCount + kSlotOddsRowCount + kOlimarRowCount;
        if (p != s_dynRows + kDynRowTotal)
        {
            TM_LOG("pages: row slice mismatch (%d vs %d)\n", static_cast<int>(p - s_dynRows), kDynRowTotal);
            return false;
        }
        return true;
    }

#pragma force_active on
    void pagesBindStrings(const char* buf, u32 rawLen)
    {
        s_pageStrBuf = buf;
        s_pageStrLen = buf != NULL ? rawLen : 0u;
        if (s_dynRows != NULL)
        {
            if (!bindAllPages())
            {
                pagesDetach();
            }
        }
    }
#pragma force_active reset

    void pagesAttach()
    {
        if (s_dynRows == NULL)
        {
            s_dynRows = static_cast<Option*>(game::allocStockOrNetworkZero(static_cast<u32>(sizeof(Option) * kDynRowTotal)));
        }
        if (s_dynRows == NULL || !bindAllPages())
        {
            pagesDetach();
        }
    }

    void pagesDetach()
    {
        s_pageStrBuf = NULL;
        s_pageStrLen = 0u;
        s_scenRows = NULL;
        s_labRows = NULL;
        s_labPageSync = NULL;
        detachCpuPages();
        detachStageCastPage();
        detachOsdMenuPage();
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_dynRows));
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
#else
    void syncLabPage(u32 op)
    {
        if (op == 0u)
        {
            olimarSyncFromSettings();
        }
        else if (op == 1u)
        {
            autoSelectSlotOddsSide();
        }
        else if (op == 2u)
        {
            syncSlotOddsSide();
        }
    }
#endif

    // Indexed by PageId.
    extern const Page* const kPages[P_COUNT] = {
        &kGeneral,         &kCpuOptions,   &kRecording,      &kDisplayOptions, &kOsdMenu,        &kStageCast,
        &kControls,        &kScenarios,    &kDebug,          &kTechOptions,    &kAdvancedCounter, &kRecordingSlots,
        &kFrameEditor,     &kSlotOdds,  &kP1Overlays,    &kCpuOverlays,    &kP1Info,        &kCpuInfo,
        &kFighterSwap,     &kCpuCounters,  &kCounterPool,    &kOlimar,         &kOsdIndividual,  &kTechWeights,
        &kComboMeters,     &kHudOverlays,  &kResetData,      &kSavestates,     &kLabItems
    };
}
}
}
