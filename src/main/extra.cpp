#include "main/extra.h"

#include <OS/OSLink.h>
#include <stddef.h>
#include <string.h>

#ifdef __MWERKS__
#include <gf/gf_heap_manager.h>
#include "main/display/debug_draw.h"
#include "main/game/overlays.h"
#include "main/game/training_controller.h"
#endif
#include "main/record/slots.h"
#include "main/record/start_state.h"
#include "main/savestate/snapshot.h"
#include "main/savestate/tms_format.h"
#include "main/services.h"
#ifndef __MWERKS__
#include "main/lab_internal.h"
#include "main/storage/recording_file.h"
#include "main/ui/menu.h"
#endif
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/interface.h"
#include "shared/per_char_bests.h"
#include "shared/pplus_addrs.h"
#include "shared/log.h"
#include "shared/perf.h"

#ifndef TM_STUB_MODULE_ID
#define TM_STUB_MODULE_ID 21581
#endif

namespace tm {
namespace main {
    TM_STATIC_ASSERT(sizeof(ExtraHooks) <= 0xFFFFu, tm_extra_hooks_size_fits_u16);
    static const ExtraHooks* s_hooks = NULL;
    static u32 s_extraModAddr[2] = {0u, 0u};

    // Exclude the extra (slot 1, ID +3) or extra2 (slot 2, ID +4) module's
    // gfMemoryPool payload [block, block + payloadLen) from savestate snapshots
    // (slot 0 belongs to recording storage). PokemonResource and
    // AssistFigureResource are walked by snapshot.cpp, so leaving our RELs out
    // keeps snapshots tiny and preserves live state across savestate loads.
    static void syncModuleSavestateExclusion(u32 slot, u32 modId, bool present)
    {
        u32 idx = slot == 2u ? 1u : 0u;
        s_extraModAddr[idx] = 0u;
        savestate::setOwnExclusionAt(slot, 0, 0);
        if (!present)
        {
            return;
        }
        OSModuleInfo* const* head = reinterpret_cast<OSModuleInfo* const*>(addrs::os::kModuleHead);
        OSModuleInfo* m = *head;
        for (u32 count = 0; game::isRam(m) && count < 64; count++)
        {
            if (m->id == modId)
            {
                u32 blockAddr = reinterpret_cast<u32>(m);
                s_extraModAddr[idx] = blockAddr;
                const u8* hdr = reinterpret_cast<const u8*>(blockAddr - 0x20);
                if (game::isRam(hdr))
                {
                    u32 total = game::wordAt(hdr, 4);
                    if (total > 0x20 && (total & 0x1F) == 0)
                    {
                        u32 payloadLen = total - 0x20;
                        savestate::setOwnExclusionAt(slot, blockAddr, payloadLen);
                        TM_LOG("main: extra%s savestate exclusion %08x +%x\n", slot == 2 ? "2" : "", blockAddr,
                               payloadLen);
                    }
                }
                return;
            }
            m = m->link.next;
        }
    }

    bool extraUsesHeap(u32 heapId)
    {
#ifdef __MWERKS__
        if (heapId >= 0x47u)
        {
            return false;
        }
        const void* pool = gfHeapManager::getHeap(static_cast<Heaps::HeapType>(heapId));
        if (!game::isRam(pool))
        {
            return false;
        }
        u32 start = game::wordAt(pool, 0x4u);
        u32 end = game::wordAt(pool, 0x8u);
        for (u32 i = 0u; i < 2u; i++)
        {
            u32 a = s_extraModAddr[i];
            if (a != 0u && a >= start && a < end)
            {
                return true;
            }
        }
#else
        (void)heapId;
#endif
        return false;
    }

    // Only the extra module calls these: kept from the linker's stripping,
    // as anything else only the extra module uses must be.
#pragma force_active on
    void setSlot2Exclusion(u32 modId)
    {
        syncModuleSavestateExclusion(2, modId, modId != 0u);
    }

    bool setExtraHooks(const ExtraHooks* hooks)
    {
        if (hooks != NULL
            && (hooks->abiMagic != kExtraHooksMagic
                || hooks->abiVersion != kExtraHooksVersion
                || hooks->abiSize != static_cast<u16>(sizeof(ExtraHooks))))
        {
            s_hooks = NULL;
            syncModuleSavestateExclusion(1, TM_STUB_MODULE_ID + 3, false);
            TM_LOG("main: extra hooks ABI mismatch (magic=%08x ver=%u size=%u, want %08x/%u/%u)\n",
                   hooks->abiMagic, static_cast<u32>(hooks->abiVersion), static_cast<u32>(hooks->abiSize),
                   static_cast<u32>(kExtraHooksMagic), static_cast<u32>(kExtraHooksVersion),
                   static_cast<u32>(sizeof(ExtraHooks)));
            return false;
        }
        s_hooks = hooks;
        syncModuleSavestateExclusion(1, TM_STUB_MODULE_ID + 3, hooks != NULL);
        TM_LOG("main: extra module %s\n", hooks != NULL ? "registered" : "gone");
        return true;
    }
#pragma force_active reset

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void callVoid(u32 off)
    {
        if (s_hooks != NULL)
        {
            typedef void (*Fn)();
            Fn fn = *reinterpret_cast<const Fn*>(reinterpret_cast<const u8*>(s_hooks) + off);
            if (fn != NULL)
            {
                fn();
            }
        }
    }

    static bool callBool(u32 off)
    {
        if (s_hooks != NULL)
        {
            typedef bool (*Fn)();
            Fn fn = *reinterpret_cast<const Fn*>(reinterpret_cast<const u8*>(s_hooks) + off);
            if (fn != NULL)
            {
                return fn();
            }
        }
        return false;
    }

    static bool callBoolInt(u32 off, int arg)
    {
        if (s_hooks != NULL)
        {
            typedef bool (*Fn)(int);
            Fn fn = *reinterpret_cast<const Fn*>(reinterpret_cast<const u8*>(s_hooks) + off);
            if (fn != NULL)
            {
                return fn(arg);
            }
        }
        return false;
    }

    static void callMatch(u32 off, const game::MatchState& match)
    {
        if (s_hooks != NULL)
        {
            typedef void (*Fn)(const game::MatchState&);
            Fn fn = *reinterpret_cast<const Fn*>(reinterpret_cast<const u8*>(s_hooks) + off);
            if (fn != NULL)
            {
                fn(match);
            }
        }
    }

    static void callMatchBool(u32 off, const game::MatchState& match, bool menuOpen)
    {
        if (s_hooks != NULL)
        {
            typedef void (*Fn)(const game::MatchState&, bool);
            Fn fn = *reinterpret_cast<const Fn*>(reinterpret_cast<const u8*>(s_hooks) + off);
            if (fn != NULL)
            {
                fn(match, menuOpen);
            }
        }
    }

    void extraRender(u32 renderCall, const game::MatchState& match)
    {
        if (s_hooks != NULL && s_hooks->render != NULL)
        {
            s_hooks->render(renderCall, match);
        }
    }

#ifdef __MWERKS__
#pragma force_active on
#endif
    bool extraAlterRow() { return callBool(offsetof(ExtraHooks, alterRow)); }
    void extraAlterEdited() { callVoid(offsetof(ExtraHooks, alterEdited)); }
#ifdef __MWERKS__
#pragma force_active reset
#endif
    bool extraLoaded() { return s_hooks != NULL; }
    bool extraHasLedgeHud() { return s_hooks != NULL && s_hooks->ledgeHud != NULL; }
    bool extraHasSettingsModal() { return s_hooks != NULL && s_hooks->settingsModal != NULL; }

    static bool rngCall(int call) { return callBoolInt(offsetof(ExtraHooks, characterLab), call); }
    static bool stageCall(int call) { return callBoolInt(offsetof(ExtraHooks, stageOptions), call); }

    static void callInt(u32 off, int arg)
    {
        if (s_hooks != NULL)
        {
            typedef void (*Fn)(int);
            Fn fn = *reinterpret_cast<const Fn*>(reinterpret_cast<const u8*>(s_hooks) + off);
            if (fn != NULL)
            {
                fn(arg);
            }
        }
    }

    static void callBoolArg(u32 off, bool arg)
    {
        if (s_hooks != NULL)
        {
            typedef void (*Fn)(bool);
            Fn fn = *reinterpret_cast<const Fn*>(reinterpret_cast<const u8*>(s_hooks) + off);
            if (fn != NULL)
            {
                fn(arg);
            }
        }
    }

    void extraScenarioCall(int call) { callInt(offsetof(ExtraHooks, scenarioCall), call); }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void extraCharacterLab() { rngCall(kCharLabApply); }
    bool extraPeachRows() { return rngCall(kCharLabPeach); }
    bool extraGameWatchRows() { return rngCall(kCharLabGameWatch); }
    bool extraLuigiRows() { return rngCall(kCharLabLuigi); }
    bool extraSamusRows() { return rngCall(kCharLabSamus); }
    bool extraMewtwoRows() { return rngCall(kCharLabMewtwo); }
    bool extraLucarioRows() { return rngCall(kCharLabLucario); }
    bool extraWarioRows() { return rngCall(kCharLabWario); }
    bool extraDonkeyKongRows() { return rngCall(kCharLabDonkeyKong); }
    bool extraIvysaurRows() { return rngCall(kCharLabIvysaur); }
    bool extraRobRows() { return rngCall(kCharLabRob); }
    bool extraLucasRows() { return rngCall(kCharLabLucas); }
    bool extraSquirtleRows() { return rngCall(kCharLabSquirtle); }
    bool extraSheikRows() { return rngCall(kCharLabSheik); }
    bool extraDededeRows() { return rngCall(kCharLabDedede); }
    bool extraSnakeRows() { return rngCall(kCharLabSnake); }
    bool extraGanondorfRows() { return rngCall(kCharLabGanondorf); }
    bool extraIceClimbersRows() { return rngCall(kCharLabIceClimbers); }
    bool extraOlimarRows() { return rngCall(kCharLabOlimar); }
    bool extraOlimarP1() { return rngCall(kCharLabOlimarP1); }
    bool extraFloatDjcP1() { return rngCall(kCharLabFloatDjcP1); }
    bool extraBowserRows() { return rngCall(kCharLabBowser); }
    bool extraWarioManRows() { return rngCall(kCharLabWarioMan); }
    bool extraZssRows() { return rngCall(kCharLabZss); }
    bool extraIkeRows() { return rngCall(kCharLabIke); }
    bool extraKnucklesRows() { return rngCall(kCharLabKnuckles); }
    bool extraMetaKnightRows() { return rngCall(kCharLabMetaKnight); }
    bool extraPitRows() { return rngCall(kCharLabPit); }
    bool extraCharizardRows() { return rngCall(kCharLabCharizard); }
    bool extraKirbyRows() { return rngCall(kCharLabKirby); }
    bool extraStartItemRows() { return rngCall(kCharLabStartItem); }
    void extraOlimarAction(u32 action, u32 dpadHeld, u32 dpadPressed)
    {
        if (s_hooks != NULL && s_hooks->olimarAction != NULL)
        {
            s_hooks->olimarAction(action, dpadHeld, dpadPressed);
        }
    }
#pragma force_active on
    const char* extraSubmenuSummary(u8 targetPageId, char* buf, u32 cap)
    {
        if (s_hooks == NULL || s_hooks->submenuSummary == NULL || buf == NULL || cap == 0u)
        {
            return NULL;
        }
        return s_hooks->submenuSummary(targetPageId, buf, cap);
    }
#pragma force_active reset
    bool extraCharacterLabPage() { return rngCall(kCharLabAny); }

    void extraStageOptionsTick() { stageCall(kStageTick); }
    void extraStageOptionsChanged() { stageCall(kStageChanged); }
    void extraStageOptionsSavestateLoaded() { stageCall(kStageSavestateLoaded); }
    bool extraStageOptionsPage() { return stageCall(kStagePage); }
    bool extraStageHazardsRow() { return stageCall(kStageHazardsRow); }
    bool extraStagePlatformsRow() { return stageCall(kStagePlatformsRow); }
    bool extraStageFodRow() { return stageCall(kStageFodRow); }

    bool extraDiRow() { return s_hooks != NULL; }
    void extraDiDraw(const game::MatchState& match)
    {
        TM_PERF_SCOPE(kDiDraw);
        callMatch(offsetof(ExtraHooks, diDraw), match);
    }
    void extraDiReset() { callVoid(offsetof(ExtraHooks, diReset)); }
    void extraDiHideDrawDi(bool hide) { callBoolArg(offsetof(ExtraHooks, diHideDrawDi), hide); }

    void extraHeatmapDraw(const game::MatchState& match) { callMatch(offsetof(ExtraHooks, heatmapDraw), match); }
    void extraHeatmapReset() { callVoid(offsetof(ExtraHooks, heatmapReset)); }
    void extraGrabVizDraw(const game::MatchState& match) { callMatch(offsetof(ExtraHooks, grabVizDraw), match); }

    int extraActIn(Fighter* fighter, int* how)
    {
        if (how != NULL)
        {
            *how = kActNone;
        }
        if (s_hooks != NULL && s_hooks->actIn != NULL)
        {
            return s_hooks->actIn(fighter, how);
        }
        return -1;
    }

    void extraFrameData() { callVoid(offsetof(ExtraHooks, frameData)); }

    bool extraAdvantageMeasured(const game::Advantage& r)
    {
        if (s_hooks != NULL && s_hooks->advantageMeasured != NULL)
        {
            return s_hooks->advantageMeasured(r);
        }
        return false;
    }

    bool extraShieldHoldFullMove(int defenderPlayerNo, int defenderEntryId, const cpu::View& v, bool newHit)
    {
        if (s_hooks != NULL && s_hooks->shieldHoldFullMove != NULL)
        {
            return s_hooks->shieldHoldFullMove(defenderPlayerNo, defenderEntryId, v, newHit);
        }
        return false;
    }

    bool extraPPlusRecovery(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
        if (s_hooks != NULL && s_hooks->pplusRecovery != NULL)
        {
            return s_hooks->pplusRecovery(who, v, f, out, lastButtons);
        }
        return false;
    }

    void extraPPlusRecoveryReset(int slot) { callInt(offsetof(ExtraHooks, pplusRecoveryReset), slot); }

    void extraComboDraw(const game::MatchState& match) { callMatch(offsetof(ExtraHooks, comboDraw), match); }
    void extraComboReset() { callVoid(offsetof(ExtraHooks, comboReset)); }

    int extraAdaptiveBias(int cpuPlayerNo, int list, bool inCounter, float opponentDist, bool commit)
    {
        if (s_hooks != NULL && s_hooks->adaptiveBias != NULL)
        {
            return s_hooks->adaptiveBias(cpuPlayerNo, list, inCounter, opponentDist, commit);
        }
        return -1;
    }

    void extraAdaptiveReset() { callVoid(offsetof(ExtraHooks, adaptiveReset)); }
#ifdef __MWERKS__
#pragma force_active on
#endif
    void extraScenarioChanged() { extraScenarioCall(kScenarioChanged); }
    void extraScenarioResetNow() { extraScenarioCall(kScenarioResetNow); }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    bool extraScenarioCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons)
    {
        if (s_hooks != NULL && s_hooks->scenarioCpuStep != NULL)
        {
            return s_hooks->scenarioCpuStep(who, v, f, out, lastButtons);
        }
        return false;
    }

    void extraScenarioSavedView(Settings& out)
    {
        if (s_hooks != NULL && s_hooks->scenarioSavedView != NULL)
        {
            s_hooks->scenarioSavedView(out);
        }
    }

    bool extraFighterSwapRow() { return callBool(offsetof(ExtraHooks, fighterSwapRow)); }
    void extraFighterSwapChanged() { callVoid(offsetof(ExtraHooks, fighterSwapChanged)); }
    void extraFighterSwapApply() { callVoid(offsetof(ExtraHooks, fighterSwapApply)); }
    bool extraFighterSwapBusy() { return callBool(offsetof(ExtraHooks, fighterSwapBusy)); }

    const char* extraOptionDesc(u8 pageId, u8 row)
    {
        if (s_hooks != NULL && s_hooks->optionDesc != NULL)
        {
            return s_hooks->optionDesc(pageId, row);
        }
        return NULL;
    }

#pragma force_active on
    void extraDrawPageOverlay(u8 pageId, bool railMode)
    {
        if (s_hooks != NULL && s_hooks->drawPageOverlay != NULL)
        {
            s_hooks->drawPageOverlay(pageId, railMode);
        }
    }
#pragma force_active reset

    bool extraInfoWanted() { return callBool(offsetof(ExtraHooks, infoWanted)); }
    void extraInfoStep(bool previousRan) { callBoolArg(offsetof(ExtraHooks, infoStep), previousRan); }
    void extraInfoDraw() { callVoid(offsetof(ExtraHooks, infoDraw)); }
    void extraInfoReset() { callVoid(offsetof(ExtraHooks, infoReset)); }
    void extraInfoApplyPreset(int side) { callInt(offsetof(ExtraHooks, infoApplyPreset), side); }

    void extraInputViewerDraw(const game::MatchState& match, bool menuOpen)
    {
        callMatchBool(offsetof(ExtraHooks, inputViewerDraw), match, menuOpen);
    }

    u32 extraDebugDraw(u32 subOp, const void* ptr)
    {
        if (s_hooks != NULL && s_hooks->debugDraw != NULL)
        {
            return s_hooks->debugDraw(subOp, ptr);
        }
        return 0u;
    }

    void extraDiCompassDraw(const game::MatchState& match, bool menuOpen)
    {
        callMatchBool(offsetof(ExtraHooks, diCompassDraw), match, menuOpen);
    }

    void extraPsaInspectorDraw(const game::MatchState& match, bool menuOpen)
    {
        callMatchBool(offsetof(ExtraHooks, psaInspectorDraw), match, menuOpen);
    }

    void extraTimingBarDraw(const game::MatchState& match)
    {
        callMatch(offsetof(ExtraHooks, timingBarDraw), match);
    }

    u32 extraDrill(u32 phase, gfPadStatus* pads)
    {
        if (s_hooks != NULL && s_hooks->drillHook != NULL)
        {
            return s_hooks->drillHook(phase, pads);
        }
        return 0u;
    }

    float extraOsdTopStartY(bool isTopRight)
    {
        if (s_hooks != NULL && s_hooks->osdTopStartY != NULL)
        {
            return s_hooks->osdTopStartY(isTopRight);
        }
        return 0.0f;
    }

    u32 extraCredits(u32 op, const MenuPad* pad)
    {
        if (s_hooks != NULL && s_hooks->creditsHook != NULL)
        {
            return s_hooks->creditsHook(op, pad);
        }
        return 0u;
    }

    int extraLedgeHud(bool draw)
    {
        if (s_hooks != NULL && s_hooks->ledgeHud != NULL)
        {
            return s_hooks->ledgeHud(draw);
        }
        return 0;
    }

    u32 extraSettingsModal(u32 op, const void* arg)
    {
        if (s_hooks != NULL && s_hooks->settingsModal != NULL)
        {
            return s_hooks->settingsModal(op, arg);
        }
        return 0u;
    }

    void extraDebugOverlay(u32 call, const game::MatchState& match)
    {
        if (s_hooks != NULL && s_hooks->debugOverlay != NULL)
        {
            s_hooks->debugOverlay(call, match);
        }
    }

    void extraRecordHudDraw(const record::HudInfo& info)
    {
        if (s_hooks != NULL && s_hooks->recordHudDraw != NULL)
        {
            s_hooks->recordHudDraw(info);
        }
    }

    void extraMatchHud(u32 op, s32 arg, const game::MatchState* match)
    {
        if (s_hooks != NULL && s_hooks->matchHud != NULL)
        {
            s_hooks->matchHud(op, arg, match);
        }
    }

    void extraCodeMenuSync() { callVoid(offsetof(ExtraHooks, codeMenuSync)); }
    void extraTrainingDamageStep(const game::MatchState& match)
    {
        callMatch(offsetof(ExtraHooks, trainingDamageStep), match);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void callOverlays(u32 op, bool live, const void* arg)
    {
        if (s_hooks != NULL && s_hooks->overlaysOp != NULL)
        {
            s_hooks->overlaysOp(op, live, arg);
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void extraOverlaysApply(bool live, const game::OverlayConfig& config) { callOverlays(0u, live, &config); }
    void extraOverlaysClear() { callOverlays(1u, false, NULL); }
    void extraOverlaysFixCamera(void* fighter) { callOverlays(2u, false, fighter); }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static u32 callRecordingFile(u32 op)
    {
        if (s_hooks != NULL && s_hooks->recordingFile != NULL)
        {
            return s_hooks->recordingFile(op);
        }
#ifndef __MWERKS__
        if (op == 0u)
        {
            storage::recordingUpdate();
        }
        else if (op == 1u)
        {
            storage::exportRecording();
        }
        else if (op == 2u)
        {
            return storage::exportAvailable() ? 1u : 0u;
        }
#endif
        return 0u;
    }

    static u32 callBackend(u32 op, u32 arg, const void* ptr)
    {
        return (s_hooks != NULL && s_hooks->backendHook != NULL) ? s_hooks->backendHook(op, arg, ptr) : 0u;
    }

    static bool callBackendBool(u32 op, u32 arg)
    {
        return callBackend(op, arg, NULL) != 0u;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void extraRecordingUpdate() { callRecordingFile(0u); }
#ifdef __MWERKS__
#pragma force_active on
#endif
    void extraExportRecording() { callRecordingFile(1u); }
    bool extraExportAvailable() { return callRecordingFile(2u) != 0u; }
#ifdef __MWERKS__
#pragma force_active reset
#endif

    void extraScriptClaim(const cpu::Owner& who) { callBackend(5u, 0u, &who); }
    u32 extraFighterSwapGrid(u32 op, const MenuPad* pad) { return callBackend(16u, op, pad); }
    void extraIkeQdRelease(int entryId) { callBackend(21u, static_cast<u32>(entryId), NULL); }
    bool extraIcHoldSpot(int entryId) { return callBackendBool(22u, static_cast<u32>(entryId)); }
    u32 extraTmsOp(u32 op, const void* req)
    {
        if (s_hooks == NULL || s_hooks->backendHook == NULL)
        {
            return static_cast<u32>(savestate::kTmsErrIoOpen);
        }
        return s_hooks->backendHook(op, 0u, req);
    }

    void extraWarpOlimarPikmin(Fighter* olimar, u32 flags)
    {
        callBackend(26u, flags, olimar);
    }

    void extraRecordMaxComboBest(u16 hits)
    {
        if (s_hooks != NULL && s_hooks->perCharBestsOp != NULL)
        {
            s_hooks->perCharBestsOp(0u, static_cast<u32>(hits));
            return;
        }
#ifndef __MWERKS__
        drills::Session* sess = drills::sessionIn(services().settings());
        if (sess != NULL)
        {
            drills::recordPerCharBest(sess, drills::kBestSlotMaxCombo, drills::liveHumanGmKind(), hits);
        }
#endif
    }

    void extraResetAllBests()
    {
        if (s_hooks != NULL && s_hooks->perCharBestsOp != NULL)
        {
            s_hooks->perCharBestsOp(1u, 0u);
            return;
        }
#ifndef __MWERKS__
        drills::resetAllBests(drills::sessionIn(services().settings()));
#endif
    }

    void extraMenuDraw(const ui::MenuDef* def, ui::MenuState* state)
    {
        if (s_hooks != NULL && s_hooks->menuDraw != NULL)
        {
            s_hooks->menuDraw(def, state);
            return;
        }
#ifndef __MWERKS__
        if (def != NULL && state != NULL)
        {
            ui::menuDraw(*def, *state);
        }
        else
        {
            ui::menuDrawClosing();
        }
#endif
    }

    const char* extraFighterTechName()
    {
        if (s_hooks != NULL && s_hooks->fighterTechName != NULL)
        {
            return s_hooks->fighterTechName();
        }
        return NULL;
    }

    void extraLabMenuStep(int openPort, bool openStart)
    {
        if (s_hooks != NULL && s_hooks->labMenuStep != NULL)
        {
            s_hooks->labMenuStep(openPort, openStart);
        }
    }
}

#ifdef __MWERKS__
namespace game {
#pragma force_active on
    void replayAttach(bool inSqReplay) { main::callBackend(6u, inSqReplay ? 1u : 0u, NULL); }
    void replayDetach() { main::callBackend(7u, 0u, NULL); }
    bool replaySession() { return main::callBackendBool(8u, 0u); }
    bool replayActive() { return main::callBackendBool(9u, 0u); }
    bool replayIsLabCpu(int playerNo) { return main::callBackendBool(10u, static_cast<u32>(playerNo)); }
    bool replayModalOpen() { return main::callBackendBool(11u, 0u); }
    int replayPrimaryPlayer()
    {
        u32 v = main::callBackend(23u, 0u, NULL);
        return (v >= 1u && v <= 4u) ? static_cast<int>(v - 1u) : -1;
    }
    bool replayWatchPaused() { return main::callBackendBool(24u, 0u); }
    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match)
    {
        if (main::s_hooks != NULL && main::s_hooks->replayStepPads != NULL)
        {
            main::s_hooks->replayStepPads(phase, pads, match);
        }
    }
    void replayOnFighterInput(const iface::FighterInput* call) { main::callBackend(12u, 0u, call); }
#pragma force_active reset

    void trainingControllerSuppress(u32 owner, bool on) { main::callBackend(on ? 17u : 18u, owner, NULL); }
    u32 trainingControllerOwners() { return main::callBackend(19u, 0u, NULL); }
    void trainingControllerRestore() { main::callBackend(20u, 0u, NULL); }
}

namespace display {
    void debugDrawCheck() { main::extraDebugDraw(0u); }
    void debugDrawBegin() { main::extraDebugDraw(1u); }
    void debugDrawEnd() { main::extraDebugDraw(2u); }
    void drawBoxes(Fighter* fighter) { main::extraDebugDraw(3u, fighter); }
    void drawStageCollision() { main::extraDebugDraw(4u); }
    bool boxesAvailable() { return main::extraDebugDraw(5u) != 0u; }
    bool collisionAvailable() { return main::extraDebugDraw(6u) != 0u; }
    void drawEcb(Fighter* fighter) { main::extraDebugDraw(7u, fighter); }
}

namespace record {
#pragma dont_inline on
    static Slot* storageBase()
    {
        return (main::s_hooks != NULL && main::s_hooks->recordStorageBase != NULL)
                   ? main::s_hooks->recordStorageBase()
                   : NULL;
    }
#pragma dont_inline reset

    u32 storageBytes()
    {
        return static_cast<u32>(sizeof(Slot)) * (kSides * (kSlotCount + 1));
    }

    const void* storageAddress()
    {
        return storageBase();
    }

    bool storageReady()
    {
        return storageBase() != NULL;
    }

    bool storageAllocate(bool quiet)
    {
        if (main::s_hooks != NULL && main::s_hooks->recordStorageAlloc != NULL)
        {
            return main::s_hooks->recordStorageAlloc(quiet);
        }
        return false;
    }

    void storageFree()
    {
        main::callVoid(offsetof(main::ExtraHooks, recordStorageFree));
    }

    Slot* slotAt(int side, int index)
    {
        Slot* base = storageBase();
        if (base == NULL || side < 0 || side >= kSides || index < 0 || index >= kSlotCount)
        {
            return NULL;
        }
        return &base[side * kSlotCount + index];
    }

    bool slotEmpty(const Slot& s)
    {
        return s.end == 0 || s.start >= s.end;
    }

    void slotClear(Slot& s)
    {
        s.start = kNoFrame;
        s.end = 0;
        for (int i = 0; i < kTables; i++)
        {
            s.count[i] = 0;
        }
        s.lrCount = 0;
        s.lossy = 0;
    }

    void slotWrite(Slot& s, int t, const Input& in)
    {
        if (main::s_hooks != NULL && main::s_hooks->recordSlotWrite != NULL)
        {
            main::s_hooks->recordSlotWrite(s, t, in);
        }
    }

    bool slotRead(const Slot& s, int t, Input& out)
    {
        if (main::s_hooks != NULL && main::s_hooks->recordSlotRead != NULL)
        {
            return main::s_hooks->recordSlotRead(s, t, out);
        }
        return false;
    }

    void slotCopy(Slot& to, const Slot& from)
    {
        if (&to != &from)
        {
            memcpy(&to, &from, sizeof(Slot));
        }
    }

    void slotDropFront(Slot& s, int frames)
    {
        if (main::s_hooks != NULL && main::s_hooks->recordSlotDropFront != NULL)
        {
            main::s_hooks->recordSlotDropFront(s, frames);
        }
    }

    Slot* runLogSlot(int side)
    {
        Slot* base = storageBase();
        if (base == NULL || side < 0 || side >= kSides)
        {
            return NULL;
        }
        return &base[kSides * kSlotCount + side];
    }

    void runLogClear(int side)
    {
        Slot* s = runLogSlot(side);
        if (s != NULL)
        {
            slotClear(*s);
        }
    }

    void runLogWrite(int side, int t, const Input& in)
    {
        Slot* s = runLogSlot(side);
        if (s == NULL)
        {
            return;
        }
        if (t == 0)
        {
            slotClear(*s);
        }
        slotWrite(*s, t, in);
    }

    bool runLogRead(int side, int t, Input& out)
    {
        Slot* s = runLogSlot(side);
        return s != NULL && slotRead(*s, t, out);
    }
}
#endif
}
