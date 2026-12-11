#include <cstdio>
#include <string.h>

#include "main/extra.h"
#include "main/lab.h"
#include "main/savestate/savestate.h"
#include "main/savestate/settings.h"
#include "main/storage/notice.h"
#include "main/ui/pages/page_strings.h"
#include "main/ui/pages/pages.h"

namespace tm {
namespace ui {
namespace pages {
    static char s_saveSlotVal[20];

    static void humanPercent()
    {
        lab::applyPercent(main::kSideHuman);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void refreshSavestateSlotLabel()
    {
        int count = savestate::slotCount();
        if (count <= 0)
        {
            strcpy(s_saveSlotVal, "Unavailable");
            return;
        }
        int sel = savestate::selectedSlot();
        if (sel < 0 || sel >= count)
        {
            sel = 0;
        }
        const char* state = savestate::slotHasState(sel) ? "Saved" : (savestate::slotReady(sel) ? "Auto" : "Empty");
        snprintf(s_saveSlotVal, sizeof(s_saveSlotVal), "Slot %d (%s)", sel + 1, state);
    }

    static bool moveSavestateSlot(int delta, bool wrap)
    {
        int count = savestate::slotCount();
        if (count <= 0)
        {
            return false;
        }
        int next = savestate::selectedSlot() + (delta > 0 ? 1 : (delta < 0 ? -1 : 0));
        if (wrap)
        {
            next = (next + count) % count;
        }
        else if (next < 0 || next >= count)
        {
            return false;
        }
        if (!savestate::selectSlot(next))
        {
            return false;
        }
        refreshSavestateSlotLabel();
        return true;
    }

    static void savestateAction(int op)
    {
        int sel = savestate::selectedSlot();
        if (op < 2)
        {
            if (op != 0)
            {
                savestate::requestLoad();
            }
            else
            {
                savestate::requestSave();
            }
            storage::notice(storage::kNoticeOk, "Slot %d %s on resume", sel + 1, op != 0 ? "loads" : "saves");
            return;
        }
        bool load = (op == 3);
        if (savestate::slotSdOp(sel, load) == savestate::kTmsOk && load)
        {
            savestate::requestLoad();
            refreshSavestateSlotLabel();
        }
    }

    static bool savestateGate(bool needReady, bool needExtra)
    {
        if (savestate::modeBlocked() || (needExtra && !main::extraLoaded()))
        {
            return false;
        }
        return needReady ? savestate::slotReady(savestate::selectedSlot()) : (savestate::slotCount() > 0);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    static bool savestateSlotEnabled()
    {
        refreshSavestateSlotLabel();
        return savestateGate(false, false);
    }

    static void savestateSlotPressed() { moveSavestateSlot(1, true); }
    static bool savestateCanSave() { return savestateGate(false, false); }
    static void savestateSavePressed() { savestateAction(0); }
    static bool savestateCanLoad() { return savestateGate(true, false); }
    static void savestateLoadPressed() { savestateAction(1); }
    static bool savestateCanSaveSd() { return savestateGate(true, true); }
    static void savestateSaveSdPressed() { savestateAction(2); }
    static bool savestateCanLoadSd() { return savestateGate(false, true); }
    static void savestateLoadSdPressed() { savestateAction(3); }

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool isSavestateSlotOption(const Option& o)
    {
        return o.kind == kKindFunc && o.onChange == savestateSlotPressed;
    }

    bool stepSavestateSlot(int delta)
    {
        return moveSavestateSlot(delta, false);
    }
#ifdef __MWERKS__
#pragma force_active reset
#endif

#ifndef __MWERKS__
    TM_LABELS_BEGIN(kInfiniteShields) TM_L("Off") TM_L("Until Hit") TM_L("On") TM_LABELS_END
    TM_LABELS_BEGIN(kCamera) TM_L("Normal") TM_L("Zoom") TM_L("Fixed") TM_LABELS_END
    TM_LABELS_BEGIN(kGameSpeed) TM_L("1x") TM_L("5/6x") TM_L("2/3x") TM_L("1/2x") TM_L("1/4x") TM_LABELS_END
    TM_LABELS_BEGIN(kSavestateRng) TM_L("Exact") TM_L("Fresh") TM_LABELS_END
    TM_LABELS_ASSERT(kInfiniteShields, 3, tm_gen_shields_match);
    TM_LABELS_ASSERT(kCamera, 3, tm_gen_camera_match);
    TM_LABELS_ASSERT(kGameSpeed, 5, tm_gen_speed_match);
    TM_LABELS_ASSERT(kSavestateRng, main::kSavestateRngCount, tm_gen_savestate_rng_match);

    static const Option kRows[] = {
        TM_INT("P1 Damage", general.playerPercent, 0, 999, 0, "%d%%", humanPercent),
        TM_TOGGLE("Lock P1 Damage", general.lockPlayerPercent, 0, humanPercent),
        TM_MENU("Savestates", P_SAVESTATES),
        TM_CHOICE_P("P1 Infinite Shield", general.playerInfiniteShields, kInfiniteShields, 3, cpu::kShieldsUntilHit, NULL),
        TM_TOGGLE("Frame Advance", general.frameAdvance, 0, lab::frameAdvanceChanged),
        TM_CHOICE_P("Game Speed", general.gameSpeed, kGameSpeed, 5, 0, NULL),
        TM_TOGGLE("Move Staling", general.moveStaling, 1, NULL),
        TM_CHOICE_P("Camera", general.cameraMode, kCamera, 3, 0, NULL),
        TM_TOGGLE("Respawn Auto-Drop", recording.respawnAutoDrop, 0, NULL),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Share Setup Code", NULL,
               lab::openShareCodeModal, lab::studyModalAvailable),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Warm-Up Playlist", NULL,
               lab::openWarmupModal, lab::studyModalAvailable),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Tech Guide", NULL,
               lab::openTechGuideModal, lab::studyModalAvailable),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagTabsOnly, 0, 0, 0, 0, "Brawl Training", NULL,
               lab::openTrainingMenu, NULL),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagTabsOnly | ::tm::ui::kFlagHideWhenDisabled, 0, 0, 0, 0, "Credits",
               NULL, lab::openCreditsModal, lab::creditsModalAvailable),
        TM_ROW(::tm::ui::kKindFunc, ::tm::ui::kFlagTabsOnly, 0, 0, 0, 0, "Return to Mode Select", NULL, lab::exitMatch,
               NULL)
    };

    static const Option kSavestateRows[] = {
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Savestate Slot", s_saveSlotVal, savestateSlotPressed,
               savestateSlotEnabled),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Save State", NULL, savestateSavePressed, savestateCanSave),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Load State", NULL, savestateLoadPressed, savestateCanLoad),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Save Slot to SD", NULL, savestateSaveSdPressed,
               savestateCanSaveSd),
        TM_ROW(::tm::ui::kKindFunc, 0, 0, 0, 0, 0, "Load Slot from SD", NULL, savestateLoadSdPressed,
               savestateCanLoadSd),
        TM_CHOICE_P("Savestate RNG", recording.savestateRng, kSavestateRng, main::kSavestateRngCount,
                    main::kSavestateRngExact, NULL),
        TM_INT("Random % on State Load", recording.randomPercent[0], 0, savestate::kMaxRandomPercent, 0, "%d%%", NULL)
    };
    TM_STATIC_ASSERT(TM_COUNT(kRows) + TM_COUNT(kSavestateRows) == kGeneralRowCount, general_row_count);

    extern const Page kGeneral = TM_PAGE("Lab", kRows);
    extern const Page kSavestates = TM_PAGE("Savestates", kSavestateRows);
#else
#define TM_PAGE_GEN_GENERAL
#include "page_specs_gen.h"
#undef TM_PAGE_GEN_GENERAL
#endif
}
}
}
