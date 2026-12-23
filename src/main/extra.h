#pragma once

#include <types.h>

#include "main/game/advantage.h"
#include "main/game/match.h"
#include "main/game/olimar_warp.h"

class Fighter;
struct gfPadStatus;

// The match module's side of the extra module (kind "extra", src/extra/).
// The extra module is linked against this one and calls it directly; this
// module never names anything in it, and reaches it only through the hooks
// it registers here.
namespace tm {
namespace cpu {
    struct Owner;
    struct View;
    struct Frame;
}
namespace game {
    struct OverlayConfig;
}
namespace record {
    struct HudInfo;
    struct Input;
    struct LitePlacement;
    struct Players;
    struct Slot;
}
namespace ui {
    struct MenuDef;
    struct MenuState;
}
namespace main {
    struct Settings;

    // Called once per rendered frame, after the match module has drawn.
    typedef void (*ExtraRender)(u32 renderCall, const game::MatchState& match);

    // How a fighter becomes able to act (the frame data service).
    enum ExtraActHow {
        kActNone = 0,
        kActOpen,   // it can act now
        kActScript, // its subaction script opens the interrupts
        kActEnd,    // its animation ends in a status it is free in
        kActRule,   // its status's own count (landing, shield release)
        kActStun    // hitstun or shield stun runs out
    };

    // A controller as the lab menu reads it (lab.cpp), before anything is
    // hidden from the game: buttons held and newly held (gfPadButtons), and
    // both sticks in pad units.
    struct MenuPad {
        u32 held;
        u32 pressed;
        s8 stickX, stickY;
        u8 rAnalog;
        s8 cStickX, cStickY;
        u8 controllerType; // gfPadType::PadType
        bool connected;
    };

    enum {
        kExtraHooksMagic = 0x544D4548u, // "TMEH"
        kExtraHooksVersion = 1u
    };

    struct ExtraHooks {
        // ABI handshake at offset 0 so mismatched/truncated structs fail before
        // any field read past byte 8 in main::setExtraHooks().
        u32 abiMagic;
        u16 abiVersion;
        u16 abiSize;
        ExtraRender render;
        // Training lab tools that live in the extra module (extra/lab_tools.h).
        bool (*alterRow)();
        void (*alterEdited)();
        // The DI Display (extra/di_display.h).
        void (*diDraw)(const game::MatchState& match);
        void (*diReset)();
        void (*diHideDrawDi)(bool hide);
        // The frame data service (extra/frame_data.h).
        int (*actIn)(Fighter* fighter, int* how);
        void (*frameData)();
        bool (*advantageMeasured)(const game::Advantage& r);
        bool (*shieldHoldFullMove)(int defenderPlayerNo, int defenderEntryId, const cpu::View& v, bool newHit);
        // The Character RNG page (extra/character_lab.h): a CharacterLabCall.
        bool (*characterLab)(int call);
        // The Stage Options page (extra/stage_options.h): a StageOptionsCall.
        bool (*stageOptions)(int call);
        // PPlusAI offstage recovery engine (extra/pplus_recovery.h).
        bool (*pplusRecovery)(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);
        void (*pplusRecoveryReset)(int slot);
        // Combo Trainer backend (extra/combo_lab.h).
        void (*comboDraw)(const game::MatchState& match);
        void (*comboReset)();
        // Hitbox Heatmap (extra/hitbox_heatmap.h).
        void (*heatmapDraw)(const game::MatchState& match);
        void (*heatmapReset)();
        // Adaptive CPU backend (extra/adaptive_cpu.h).
        int (*adaptiveBias)(int cpuPlayerNo, int list, bool inCounter, float opponentDist, bool commit);
        void (*adaptiveReset)();
        // Unified P+ Lab Scenario Presets (extra/scenario_presets.h).
        void (*scenarioCall)(int call);
        bool (*scenarioCpuStep)(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);
        void (*scenarioSavedView)(Settings& out);
        // Grab / Tether / Item-Catch Visualizer (extra/grab_visualizer.h).
        void (*grabVizDraw)(const game::MatchState& match);
        // Mid-session Fighter Swap (extra/fighter_swap.h).
        bool (*fighterSwapRow)();
        void (*fighterSwapChanged)();
        void (*fighterSwapApply)();
        bool (*fighterSwapBusy)();
        // Single-line option descriptions (extra/menu_descriptions.h).
        const char* (*optionDesc)(u8 pageId, u8 row);
        // Native Brawl/P+ page overlays (extra/ui_assets.h).
        void (*drawPageOverlay)(u8 pageId, bool railMode);
        // Per-fighter Info Display panels (main/ui/info_display.cpp, linked in extra).
        bool (*infoWanted)();
        void (*infoStep)(bool previousRan);
        void (*infoDraw)();
        void (*infoReset)();
        void (*infoApplyPreset)(int side);
        // Multi-controller Input Viewer (extra/input_viewer.h).
        void (*inputViewerDraw)(const game::MatchState& match, bool menuOpen);
        // Debug hitbox/ECB/stage-collision drawing (main/display/debug_draw.cpp, linked in extra).
        // subOp: 0=check, 1=begin, 2=end, 3=drawBoxes(Fighter*), 4=drawStageCollision,
        //        5=boxesAvailable, 6=collisionAvailable, 7=drawEcb(Fighter*).
        u32 (*debugDraw)(u32 subOp, const void* ptr);
        // Live DI Vector Picker 2D unit-circle compass (extra/di_display.cpp).
        void (*diCompassDraw)(const game::MatchState& match, bool menuOpen);
        // Live read-only PSA AnimCmd 11-Thread & FSM Inspector (extra/psa_inspector.h).
        void (*psaInspectorDraw)(const game::MatchState& match, bool menuOpen);
        // Overhead 3D Timing Helper Meter (extra/input_timing_bar.h).
        void (*timingBarDraw)(const game::MatchState& match);
        // Native Skill Drill HUD & End-Screen Modal (extra/drill_hud.h).
        // pads != NULL: handle pad phase, return 1 if consumed; pads == NULL: bit 0 active, bit 1 modal open.
        u32 (*drillHook)(u32 phase, gfPadStatus* pads);
        // TopLeft/TopRight OSD start Y stepped below active extra overlay columns.
        float (*osdTopStartY)(bool isTopRight);
        // Olimar Lab Kit (extra/olimar_lab.h): OlimarAction + D-pad held/pressed masks.
        void (*olimarAction)(u32 action, u32 dpadHeld, u32 dpadPressed);
        const char* (*submenuSummary)(u8 targetPageId, char* buf, u32 cap);
        // Native Wii GX Credits modal (extra/credits_modal.h).
        u32 (*creditsHook)(u32 op, const MenuPad* pad);
        // Ledgedash HUD (main/ui/ledgedash_hud.cpp, linked in extra).
        // draw == false: returns visible cell count (0 if hidden); draw == true: draws HUD.
        int (*ledgeHud)(bool draw);
        // v1 -> v2 Settings Update modal (main/ui/settings_modal.cpp, linked in extra).
        // op 0 = step(const SettingsModalInput*), op 1 = draw().
        u32 (*settingsModal)(u32 op, const void* arg);
        // Debug text overlay (main/ui/debug_overlay.cpp, linked in extra).
        void (*debugOverlay)(u32 call, const game::MatchState& match);
        // Recording seekbar HUD (main/record/hud.cpp, linked in extra2).
        void (*recordHudDraw)(const record::HudInfo& info);
        // Native Training match HUD (main/ui/match_hud.cpp, linked in extra).
        // op 0 = showMatchTimer(arg), 1 = showComboCounter(arg), 2 = resetCounterCache, 3 = matchHudApply(*match).
        void (*matchHud)(u32 op, s32 arg, const game::MatchState* match);
        // Training Code Menu combo block sync (main/game/code_menu.cpp, linked in extra2).
        void (*codeMenuSync)();
        // Recording SD export/import (main/storage/recording_file.cpp, linked in extra).
        // op 0 = recordingUpdate, 1 = exportRecording, 2 = exportAvailable.
        u32 (*recordingFile)(u32 op);
        // Backend helpers linked in extra/extra2 (script_source, replay_takeover, tms_streamer, training_controller).
        // op 5 = cpu::scriptClaim, 6 = replayAttach, 7 = replayDetach,
        // 8 = replaySession, 9 = replayActive, 10 = replayIsLabCpu,
        // 11 = replayModalOpen, 12 = replayOnFighterInput, 13..15 = tms stream ops,
        // 16 = fighterSwapGrid, 17..20 = trainingController ops, 21..22 = fighterKitsInputOp,
        // 26 = warpOlimarPikmin.
        u32 (*backendHook)(u32 op, u32 arg, const void* ptr);
        // Replay pad stepping (dedicated slot so training pad paths do not
        // merge statically with replay takeover's savestate capture stack).
        void (*replayStepPads)(u32 phase, gfPadStatus* pads, const game::MatchState& match);
        // Per-character Personal Bests (shared/per_char_bests.cpp, linked in extra).
        // op 0 = record max combo best (arg = hits), op 1 = reset all bests.
        void (*perCharBestsOp)(u32 op, u32 arg);
        // Recording slot storage and packed I/O (main/record/slots.cpp, linked in extra).
        bool (*recordStorageAlloc)(bool quiet);
        void (*recordStorageFree)();
        record::Slot* (*recordStorageBase)();
        void (*recordSlotWrite)(record::Slot& s, int t, const record::Input& in);
        bool (*recordSlotRead)(const record::Slot& s, int t, record::Input& out);
        void (*recordSlotDropFront)(record::Slot& s, int frames);
        // Lab menu renderer (main/ui/menu_draw.cpp, linked in extra).
        // def != NULL && state != NULL draws open menu; def == NULL draws closing fade.
        void (*menuDraw)(const ui::MenuDef* def, ui::MenuState* state);
        // Active P1 fighter-specific tech label for character-aware Fighter Tech OSD.
        const char* (*fighterTechName)();
        // Lab menu open/step driver (main/lab_menu_driver.cpp, linked in extra2).
        void (*labMenuStep)(int openPort, bool openStart);
        // Training pause CPU damage guard (main/game/training_damage.cpp, linked in extra2).
        void (*trainingDamageStep)(const game::MatchState& match);
        // Fighter colour overlays & hiding (main/game/overlays.cpp, linked in extra2).
        // op 0 = apply (arg = const OverlayConfig*), 1 = clear, 2 = fixCamera (arg = Fighter*).
        void (*overlaysOp)(u32 op, bool live, const void* arg);
    };

    static inline void initExtraHooks(ExtraHooks& hooks)
    {
        u8* p = reinterpret_cast<u8*>(&hooks);
        for (u32 i = 0u; i < static_cast<u32>(sizeof(hooks)); i++)
        {
            p[i] = 0u;
        }
        hooks.abiMagic = kExtraHooksMagic;
        hooks.abiVersion = kExtraHooksVersion;
        hooks.abiSize = static_cast<u16>(sizeof(ExtraHooks));
    }

    enum CreditsOp {
        kCreditsAvailable = 0,
        kCreditsOpen = 1,
        kCreditsStep = 2,
        kCreditsForceClose = 3
    };

    enum OlimarAction {
        kOlimarPreStep = 0,
        kOlimarMoveLead = 1,
        kOlimarSavestateLoaded = 2,
        kOlimarApplyStartLineup = 3
    };

    // What the match module asks of the Scenario Presets engine.
    enum ScenarioCall {
        kScenarioChanged = 0,
        kScenarioResetNow,
        kScenarioSavestateSaving,
        kScenarioSavestateLoaded,
        kScenarioSettingsReset,
        kScenarioCyclePlatform,
        kScenarioComboReposition,
        kScenarioStepPosUp,
        kScenarioStepPosDown,
        kScenarioSpacingCloser,
        kScenarioSpacingFarther,
        kScenarioPracticeChanged,
        kScenarioStartFloatDjcDrill,
        kScenarioStopDrill,
        kScenarioResetScenarioSettings,
        kScenarioResetDrillSettings,
        kScenarioSwapCanonicalCpu,
        kScenarioTechchasePinSpot,
        kScenarioTechchaseMoveCpu,
        kScenarioTechchaseMoveHmn,
        kScenarioEdgeguardSaveSpot,
        kScenarioLabGiveItem,
        kScenarioLabClearItems
    };

    // What the match module asks of the Character RNG / Fighter Mechanics code.
    enum CharacterLabCall {
        kCharLabApply,     // a game frame has ended, a savestate was loaded, or a row changed
        kCharLabAny,       // is any fighter with rows on this page in the match?
        kCharLabPeach,     // is a Peach in the match? (the Peach rows' `enabled`)
        kCharLabGameWatch, // is a Game & Watch in the match?
        kCharLabLuigi,     // is a Luigi in the match?
        kCharLabSamus,
        kCharLabMewtwo,
        kCharLabLucario,
        kCharLabWario,
        kCharLabDonkeyKong,
        kCharLabIvysaur,
        kCharLabRob,
        kCharLabLucas,
        kCharLabSquirtle,
        kCharLabSheik,
        kCharLabDedede,
        kCharLabSnake,
        kCharLabGanondorf,
        kCharLabIceClimbers,
        kCharLabOlimar,
        kCharLabBowser,
        kCharLabWarioMan,
        kCharLabZss,
        kCharLabIke,
        kCharLabKnuckles,
        kCharLabMetaKnight,
        kCharLabPit,
        kCharLabCharizard,
        kCharLabKirby,
        kCharLabOlimarP1,
        kCharLabFloatDjcP1,
        kCharLabStartItem
    };

    // What the match module asks of the Stage Options code.
    enum StageOptionsCall {
        kStageTick,            // once per finished game frame
        kStageChanged,         // a Stage Options row changed or settings were reset
        kStageSavestateLoaded, // a lab savestate was just restored
        kStagePage,            // Stage & Cast stage rows active check
        kStageHazardsRow,      // Hazards row `enabled`
        kStagePlatformsRow,    // Platforms row `enabled`
        kStageFodRow           // Left / Right Platform height rows `enabled`
    };

    // From the extra module's attach; NULL from its detach. The hooks must
    // stay valid until they are replaced. Returns false and clears active
    // hooks if a non-NULL table fails the ABI handshake.
    bool setExtraHooks(const ExtraHooks* hooks);
    // Registers/clears savestate exclusion slot 2 for the active slot-2 module
    // (RPLY/XLAB/XSCN/XDRL/XCHR; pass 0 to clear).
    void setSlot2Exclusion(u32 modId);

    // From the match module's render callback.
    void extraRender(u32 renderCall, const game::MatchState& match);
    // The lab tools, through the hooks. Without the extra module, the Alter
    // Inputs rows are grey.
    bool extraAlterRow();
    void extraAlterEdited();
    bool extraLoaded();
    bool extraHasLedgeHud();
    bool extraHasSettingsModal();
    // The Character RNG / Fighter Mechanics page. Without the extra module
    // nothing is forced and its rows are grey, as are a character's rows while
    // it is not in the match.
    void extraCharacterLab();
    bool extraPeachRows();
    bool extraGameWatchRows();
    bool extraLuigiRows();
    bool extraSamusRows();
    bool extraMewtwoRows();
    bool extraLucarioRows();
    bool extraWarioRows();
    bool extraDonkeyKongRows();
    bool extraIvysaurRows();
    bool extraRobRows();
    bool extraLucasRows();
    bool extraSquirtleRows();
    bool extraSheikRows();
    bool extraDededeRows();
    bool extraSnakeRows();
    bool extraGanondorfRows();
    bool extraIceClimbersRows();
    bool extraOlimarRows();
    bool extraOlimarP1();
    bool extraFloatDjcP1();
    bool extraBowserRows();
    bool extraWarioManRows();
    bool extraZssRows();
    bool extraIkeRows();
    bool extraKnucklesRows();
    bool extraMetaKnightRows();
    bool extraPitRows();
    bool extraCharizardRows();
    bool extraKirbyRows();
    bool extraStartItemRows();
    void extraOlimarAction(u32 action, u32 dpadHeld, u32 dpadPressed);
    const char* extraSubmenuSummary(u8 targetPageId, char* buf, u32 cap);
    // The Main Menu row: any character the page has rows for.
    bool extraCharacterLabPage();
    // Stage Options rows on Stage & Cast. Without the extra module, or on a
    // static stage, all Stage Options rows stay disabled.
    void extraStageOptionsTick();
    void extraStageOptionsChanged();
    void extraStageOptionsSavestateLoaded();
    bool extraStageOptionsPage();
    bool extraStageHazardsRow();
    bool extraStagePlatformsRow();
    bool extraStageFodRow();
    // Updates the Platforms row's choice labels and max index for the active
    // stage preset (implemented in main/ui/pages/stage_cast.cpp, called by
    // extra/stage_options.cpp).
    void setStagePlatformRowPreset(int preset);
    // The DI Display, through the hooks. Without the extra module its row
    // is grey, nothing is drawn and Project+'s own Draw DI is left alone.
    bool extraDiRow();
    void extraDiDraw(const game::MatchState& match);
    void extraDiReset();
    void extraDiHideDrawDi(bool hide);
    // Hitbox Heatmap, through the hooks.
    void extraHeatmapDraw(const game::MatchState& match);
    void extraHeatmapReset();
    // Grab / Tether / Item-Catch Visualizer, through the hooks.
    void extraGrabVizDraw(const game::MatchState& match);
    // The frame data service: frames until the fighter can act, read ahead from
    // its move's scripts (0 now, k when its interrupts open in the k-th coming
    // frame; -1 when unknown, not certain, or without the extra module). `how`
    // receives ExtraActHow.
    int extraActIn(Fighter* fighter, int* how);
    // Once per finished tracker frame, after the advantage tracker.
    void extraFrameData();
    // A measured frame advantage; true if the extra module showed a value
    // when the hit landed and has dealt with this one (the same: nothing
    // more; another: posted as the measured value).
    bool extraAdvantageMeasured(const game::Advantage& r);
    // CPU Shield Timing (Full Move): latches the attacker on `newHit` and
    // returns true while the shielding CPU should keep holding guard for
    // remaining hits of an ongoing multi-hit / rehit move.
    bool extraShieldHoldFullMove(int defenderPlayerNo, int defenderEntryId, const cpu::View& v, bool newHit);
    // PPlusAI recovery engine (extra/pplus_recovery.h). Returns false when
    // extra is absent or recovery is not active.
    bool extraPPlusRecovery(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);
    void extraPPlusRecoveryReset(int slot);
    // Combo Trainer 3D floating state meters and savestate reset.
    void extraComboDraw(const game::MatchState& match);
    void extraComboReset();
    // Adaptive CPU action bias (-1 when off, tracking only, below confidence,
    // or extra is absent) and savestate reset. When `commit` is false, peeks
    // without advancing mixup counters or trigger telemetry.
    int extraAdaptiveBias(int cpuPlayerNo, int list, bool inCounter, float opponentDist, bool commit);
    void extraAdaptiveReset();
    // Unified P+ Lab Scenario Presets (extra/scenario_presets.h).
    void extraScenarioCall(int call);
    void extraScenarioChanged();
    void extraScenarioResetNow();
    bool extraScenarioCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);
    void extraScenarioSavedView(Settings& out);
    // Mid-session Fighter Swap (extra/fighter_swap.h).
    bool extraFighterSwapRow();
    void extraFighterSwapChanged();
    void extraFighterSwapApply();
    bool extraFighterSwapBusy();
    // Binds the roster choice labels (stored in extra) and per-side costume
    // upper bounds onto the P_FIGHTER_SWAP page (implemented in
    // main/ui/pages/fighter_swap.cpp, called by extra/fighter_swap.cpp).
    void setFighterSwapLabels(const char* const* names, int maxIndex);
    void setFighterSwapCostumeMax(int side, int maxIndex);
    // Single-line lab menu option descriptions (extra/menu_descriptions.h).
    const char* extraOptionDesc(u8 pageId, u8 row);
    // Native Brawl/P+ page overlays (extra/ui_assets.h).
    void extraDrawPageOverlay(u8 pageId, bool railMode);
    // Per-fighter Info Display panels (linked in extra).
    bool extraInfoWanted();
    void extraInfoStep(bool previousRan);
    void extraInfoDraw();
    void extraInfoReset();
    void extraInfoApplyPreset(int side);
    // Multi-controller Input Viewer (extra/input_viewer.h).
    void extraInputViewerDraw(const game::MatchState& match, bool menuOpen);
    // P+-native Hitbox Color Modes (extra/hitbox_colors.h).
    u32 extraDebugDraw(u32 subOp, const void* ptr = NULL);
    // Live DI Vector Picker 2D unit-circle compass (extra/di_display.cpp).
    void extraDiCompassDraw(const game::MatchState& match, bool menuOpen);
    // Live read-only PSA AnimCmd 11-Thread & FSM Inspector (extra/psa_inspector.h).
    void extraPsaInspectorDraw(const game::MatchState& match, bool menuOpen);
    // Overhead 3D Timing Helper Meter (extra/input_timing_bar.h).
    void extraTimingBarDraw(const game::MatchState& match);
    // Native Skill Drill HUD & End-Screen Modal (extra/drill_hud.h).
    // Status query bits (pads == NULL):
    //   bit 0 (1u): top drill/scenario HUD active
    //   bit 1 (2u): drill end-screen modal open
    //   bit 2 (4u): drill claims D-Pad Left/Right
    //   bit 3 (8u): 3D drill/target guides active
    //   bit 4 (16u): drill claims D-Pad Down
    //   bit 5 (32u): CPU fighter is parked in Solo Standby (hidden offstage)
    //   bit 7 (128u): active scenario CPU script preempts Brain::next recovery/down
    u32 extraDrill(u32 phase, gfPadStatus* pads);
    inline bool extraCpuInStandby()
    {
        return (extraDrill(0u, NULL) & 32u) != 0u;
    }
    // TopLeft/TopRight OSD start Y stepped below active extra overlays (0 when extra absent).
    float extraOsdTopStartY(bool isTopRight);
    // In-match Credits modal single-entrypoint dispatch (0 when extra absent).
    u32 extraCredits(u32 op, const MenuPad* pad = NULL);
    // Ledgedash HUD (linked in extra): draw == false returns visible cells (0 if hidden).
    int extraLedgeHud(bool draw);
    // Settings Update modal (linked in extra): op 0 = step, op 1 = draw.
    u32 extraSettingsModal(u32 op, const void* arg);
    // Debug text overlay (linked in extra).
    void extraDebugOverlay(u32 call, const game::MatchState& match);
    // Recording seekbar HUD (linked in extra).
    void extraRecordHudDraw(const record::HudInfo& info);
    // Native Training match HUD (linked in extra).
    void extraMatchHud(u32 op, s32 arg, const game::MatchState* match);
    // Training Code Menu combo block sync (linked in extra).
    void extraCodeMenuSync();
    // Fighter colour overlays & hiding (linked in extra).
    void extraOverlaysApply(bool live, const game::OverlayConfig& config);
    void extraOverlaysClear();
    void extraOverlaysFixCamera(void* fighter);
    // Recording SD export/import (linked in extra).
    void extraRecordingUpdate();
    void extraExportRecording();
    bool extraExportAvailable();
    // Scripted CPU test claimer (linked in extra).
    void extraScriptClaim(const cpu::Owner& who);
    // Per-character Personal Bests (linked in extra).
    void extraRecordMaxComboBest(u16 hits);
    void extraResetAllBests();
    // Lab menu renderer (linked in extra): def != NULL draws menu, NULL draws closing fade.
    void extraMenuDraw(const ui::MenuDef* def, ui::MenuState* state);
    // Active P1 fighter-specific tech label (NULL when universal-only or extra absent).
    const char* extraFighterTechName();
    // Lab menu open/step driver (main/lab_menu_driver.cpp, linked in extra).
    void extraLabMenuStep(int openPort, bool openStart);
    // Interactive 8x6 Mini-CSS Stock-Icon Grid dispatch (routed via backendHook op 16).
    enum SwapGridOp {
        kSwapGridForceClose = 0,
        kSwapGridOpenP1 = 1,
        kSwapGridOpenCpu = 2,
        kSwapGridStep = 3,
        kSwapGridRandomCpu = 4
    };
    // Returns 1 while grid stays open, 2 when confirmed in Solo mode (snap to Apply Swap), 0 closed.
    u32 extraFighterSwapGrid(u32 op, const MenuPad* pad);
    // Training-only per-fighter input hooks (routed via backendHook ops 21-22 into extra2).
    void extraIkeQdRelease(int entryId);
    bool extraIcHoldSpot(int entryId);
    // True when either `extra` or `extra2` is resident inside `heapId`.
    bool extraUsesHeap(u32 heapId);
    // Training pause CPU damage guard (main/game/training_damage.cpp, linked in extra2).
    void extraTrainingDamageStep(const game::MatchState& match);
    // Persistent .tms savestate streaming (extra/tms_streamer.cpp, linked in extra2; ops 13..15).
    u32 extraTmsOp(u32 op, const void* req);
    // Olimar Pikmin warp helper (main/game/olimar_warp.cpp, linked in extra2; op 26).
    void extraWarpOlimarPikmin(Fighter* olimar, u32 flags);
}
}
