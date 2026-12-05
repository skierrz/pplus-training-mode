#include "main/extra.h"

#include <OS/OSLink.h>
#include <stddef.h>
#include <string.h>

#include "main/record/slots.h"
#include "main/record/start_state.h"
#include "main/savestate/snapshot.h"
#include "main/services.h"
#ifndef __MWERKS__
#include "main/storage/recording_file.h"
#include "main/ui/menu.h"
#endif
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

    // Exclude the extra module's gfMemoryPool payload [block, block + payloadLen)
    // from savestate snapshots (slot 1; slot 0 belongs to recording storage).
    // AssistFigureResource is walked by snapshot.cpp, so leaving extra's code,
    // .data, and .bss out keeps the heap snapshot tiny (~192 B) and preserves
    // extra's live state across savestate loads.
    static void syncExtraSavestateExclusion(bool present)
    {
        if (!present)
        {
            savestate::setOwnExclusionAt(1, 0, 0);
            return;
        }
        OSModuleInfo* const* head = reinterpret_cast<OSModuleInfo* const*>(addrs::os::kModuleHead);
        OSModuleInfo* m = *head;
        for (u32 count = 0; game::isRam(m) && count < 64; count++)
        {
            if (m->id == TM_STUB_MODULE_ID + 3)
            {
                u32 blockAddr = reinterpret_cast<u32>(m);
                const u8* hdr = reinterpret_cast<const u8*>(blockAddr - 0x20);
                if (game::isRam(hdr))
                {
                    u32 total = game::wordAt(hdr, 4);
                    if (total > 0x20 && (total & 0x1F) == 0)
                    {
                        u32 payloadLen = total - 0x20;
                        savestate::setOwnExclusionAt(1, blockAddr, payloadLen);
                        TM_LOG("main: extra savestate exclusion %08x +%x\n", blockAddr, payloadLen);
                    }
                }
                return;
            }
            m = m->link.next;
        }
    }

    // Only the extra module calls this: kept from the linker's stripping,
    // as anything else only the extra module uses must be.
#pragma force_active on
    bool setExtraHooks(const ExtraHooks* hooks)
    {
        if (hooks != NULL
            && (hooks->abiMagic != kExtraHooksMagic
                || hooks->abiVersion != kExtraHooksVersion
                || hooks->abiSize != static_cast<u16>(sizeof(ExtraHooks))))
        {
            s_hooks = NULL;
            syncExtraSavestateExclusion(false);
            TM_LOG("main: extra hooks ABI mismatch (magic=%08x ver=%u size=%u, want %08x/%u/%u)\n",
                   hooks->abiMagic, static_cast<u32>(hooks->abiVersion), static_cast<u32>(hooks->abiSize),
                   static_cast<u32>(kExtraHooksMagic), static_cast<u32>(kExtraHooksVersion),
                   static_cast<u32>(sizeof(ExtraHooks)));
            return false;
        }
        s_hooks = hooks;
        syncExtraSavestateExclusion(hooks != NULL);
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

    bool extraAlterRow() { return callBool(offsetof(ExtraHooks, alterRow)); }
    void extraAlterEdited() { callVoid(offsetof(ExtraHooks, alterEdited)); }
    bool extraLoaded() { return s_hooks != NULL; }

    static bool rngCall(int call) { return callBoolInt(offsetof(ExtraHooks, characterRng), call); }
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

    void extraCharacterRng() { rngCall(kRngApply); }
    bool extraPeachRows() { return rngCall(kRngPeach); }
    bool extraGameWatchRows() { return rngCall(kRngGameWatch); }
    bool extraLuigiRows() { return rngCall(kRngLuigi); }
    bool extraSamusRows() { return rngCall(kRngSamus); }
    bool extraMewtwoRows() { return rngCall(kRngMewtwo); }
    bool extraLucarioRows() { return rngCall(kRngLucario); }
    bool extraWarioRows() { return rngCall(kRngWario); }
    bool extraDonkeyKongRows() { return rngCall(kRngDonkeyKong); }
    bool extraIvysaurRows() { return rngCall(kRngIvysaur); }
    bool extraRobRows() { return rngCall(kRngRob); }
    bool extraLucasRows() { return rngCall(kRngLucas); }
    bool extraSquirtleRows() { return rngCall(kRngSquirtle); }
    bool extraSheikRows() { return rngCall(kRngSheik); }
    bool extraDededeRows() { return rngCall(kRngDedede); }
    bool extraSnakeRows() { return rngCall(kRngSnake); }
    bool extraGanondorfRows() { return rngCall(kRngGanondorf); }
    bool extraIceClimbersRows() { return rngCall(kRngIceClimbers); }
    bool extraOlimarRows() { return rngCall(kRngOlimar); }
    bool extraWolfRows() { return rngCall(kRngWolf); }
    bool extraOlimarP1() { return rngCall(kRngOlimarP1); }
    bool extraFloatDjcP1() { return rngCall(kRngFloatDjcP1); }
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
    bool extraCharacterRngPage() { return rngCall(kRngAny); }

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
    void extraScenarioChanged() { extraScenarioCall(kScenarioChanged); }
    void extraScenarioResetNow() { extraScenarioCall(kScenarioResetNow); }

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

#pragma force_active on
    const char* extraOptionDesc(u8 pageId, u8 row)
    {
        if (s_hooks != NULL && s_hooks->optionDesc != NULL)
        {
            return s_hooks->optionDesc(pageId, row);
        }
        return NULL;
    }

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

    bool extraDrawColoredHitboxes(Fighter* fighter)
    {
        if (s_hooks != NULL && s_hooks->drawColoredHitboxes != NULL)
        {
            return s_hooks->drawColoredHitboxes(fighter);
        }
        return false;
    }

    void extraDiCompassDraw(const game::MatchState& match, bool menuOpen)
    {
        callMatchBool(offsetof(ExtraHooks, diCompassDraw), match, menuOpen);
    }

    bool extraReversalPick(int trigger, int fighterKind, u32 roll, int& outAction, int& outDelay)
    {
        if (s_hooks != NULL && s_hooks->reversalPick != NULL)
        {
            return s_hooks->reversalPick(trigger, fighterKind, roll, outAction, outDelay);
        }
        return false;
    }

    void extraPsaInspectorDraw(const game::MatchState& match, bool menuOpen)
    {
        callMatchBool(offsetof(ExtraHooks, psaInspectorDraw), match, menuOpen);
    }

    void extraTimingMeterDraw(const game::MatchState& match)
    {
        callMatch(offsetof(ExtraHooks, timingMeterDraw), match);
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

    void extraOverlaysApply(bool live, const game::OverlayConfig& config)
    {
        if (s_hooks != NULL && s_hooks->overlaysApply != NULL)
        {
            s_hooks->overlaysApply(live, &config);
        }
    }

    void extraOverlaysClear()
    {
        if (s_hooks != NULL && s_hooks->overlaysApply != NULL)
        {
            s_hooks->overlaysApply(false, NULL);
        }
    }

    void extraOverlaysFixCamera(void* fighter)
    {
        if (s_hooks != NULL && s_hooks->overlaysFixCamera != NULL)
        {
            s_hooks->overlaysFixCamera(fighter);
        }
    }

    bool extraOverlayShowsCollision(const Fighter* fighter)
    {
        if (s_hooks != NULL && s_hooks->overlayShowsCollision != NULL)
        {
            return s_hooks->overlayShowsCollision(fighter);
        }
        return false;
    }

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

    void extraRecordingUpdate() { callRecordingFile(0u); }
    void extraExportRecording() { callRecordingFile(1u); }
    bool extraExportAvailable() { return callRecordingFile(2u) != 0u; }

    static u32 callBackend(u32 op, u32 arg, const void* ptr)
    {
        return (s_hooks != NULL && s_hooks->backendHook != NULL) ? s_hooks->backendHook(op, arg, ptr) : 0u;
    }

    void extraScriptClaim(const cpu::Owner& who) { callBackend(5u, 0u, &who); }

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
        drills::Session* s = drills::sessionIn(services().settings());
#ifdef __MWERKS__
        if (s == NULL)
        {
            return;
        }
        memset(s->best, 0, sizeof(s->best));
        if (s->perCharPtr != 0u)
        {
            drills::PerCharBests* t = reinterpret_cast<drills::PerCharBests*>(s->perCharPtr);
            if (game::isRam(t) && t->magic == drills::kPerCharBestMagic
                && t->version == drills::kPerCharBestVersion)
            {
                memset(t->val, 0, sizeof(t->val));
            }
        }
        s->resetBestsPending = 1u;
#else
        drills::resetAllBests(s);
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
}

#ifdef __MWERKS__
namespace game {
    void trainingDamageStep(const MatchState& m) { main::callBackend(0u, 0u, &m); }
    void trainingDamageRestore() { main::callBackend(1u, 0u, NULL); }
    void trainingControllerSuppress(u32 owner, bool on)
    {
        main::callBackend(2u, owner, on ? reinterpret_cast<const void*>(1u) : NULL);
    }
    u32 trainingControllerOwners() { return main::callBackend(3u, 0u, NULL); }
    void trainingControllerRestore() { main::callBackend(4u, 0u, NULL); }
    void replayAttach(bool inSqReplay) { main::callBackend(6u, inSqReplay ? 1u : 0u, NULL); }
    void replayDetach() { main::callBackend(7u, 0u, NULL); }
    bool replaySession() { return main::callBackend(8u, 0u, NULL) != 0u; }
    bool replayActive() { return main::callBackend(9u, 0u, NULL) != 0u; }
    bool replayIsLabCpu(int playerNo) { return main::callBackend(10u, static_cast<u32>(playerNo), NULL) != 0u; }
    bool replayModalOpen() { return main::callBackend(11u, 0u, NULL) != 0u; }
    void replayStepPads(u32 phase, gfPadStatus* pads, const MatchState& match)
    {
        if (main::s_hooks != NULL && main::s_hooks->replayStepPads != NULL)
        {
            main::s_hooks->replayStepPads(phase, pads, match);
        }
    }
    void replayOnFighterInput(const iface::FighterInput* call) { main::callBackend(12u, 0u, call); }
}

namespace record {
    class ExtraLiteStartState : public StartState {
    public:
        virtual const char* name() const
        {
            return "lite";
        }
        virtual bool save(const Players& who, const char*& why)
        {
            if (main::s_hooks != NULL && main::s_hooks->liteSave != NULL)
            {
                return main::s_hooks->liteSave(who, why);
            }
            why = "extra module not loaded";
            return false;
        }
        virtual bool restore(bool mirror, const int* extra, const char*& why)
        {
            if (main::s_hooks != NULL && main::s_hooks->liteRestore != NULL)
            {
                return main::s_hooks->liteRestore(mirror, extra, why);
            }
            why = "extra module not loaded";
            return false;
        }
        virtual void clear()
        {
            if (main::s_hooks != NULL && main::s_hooks->liteClear != NULL)
            {
                main::s_hooks->liteClear();
            }
        }
        virtual bool saved() const
        {
            return main::s_hooks != NULL && main::s_hooks->liteSaved != NULL && main::s_hooks->liteSaved();
        }
        virtual Players players() const
        {
            Players p = {-1, -1};
            if (main::s_hooks != NULL && main::s_hooks->litePlayers != NULL)
            {
                main::s_hooks->litePlayers(p);
            }
            return p;
        }
    };

    static ExtraLiteStartState s_extraLiteStart;

    StartState& liteStartState()
    {
        return s_extraLiteStart;
    }

    bool liteSet(const Players& who, const LitePlacement in[2], const char*& why)
    {
        if (main::s_hooks != NULL && main::s_hooks->liteSet != NULL)
        {
            return main::s_hooks->liteSet(who, in, why);
        }
        why = "extra module not loaded";
        return false;
    }

    static Slot* storageBase()
    {
        return (main::s_hooks != NULL && main::s_hooks->recordStorageBase != NULL)
                   ? main::s_hooks->recordStorageBase()
                   : NULL;
    }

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
        return main::s_hooks != NULL && main::s_hooks->recordStorageAlloc != NULL
               && main::s_hooks->recordStorageAlloc(quiet);
    }

    void storageFree()
    {
        if (main::s_hooks != NULL && main::s_hooks->recordStorageFree != NULL)
        {
            main::s_hooks->recordStorageFree();
        }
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
        return main::s_hooks != NULL && main::s_hooks->recordSlotRead != NULL
               && main::s_hooks->recordSlotRead(s, t, out);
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
