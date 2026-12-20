#pragma once

#include <types.h>

#include "main/extra.h"
#include "main/ui/hud_layout.h"

struct gfPadStatus;
class Fighter;

// Clean ABI-checked bridge between the core `extra` REL (Heaps::PokemonResource,
// loaded in Training, Offline VS, and Replay Takeover) and the Training-only
// `extra2` REL (co-located in Heaps::PokemonResource after `extra` strictly in
// Training Mode, with AssistFigureResource fallback on custom modpacks, and
// unloaded strictly LIFO before `extra`).
namespace tm {
namespace extra {
    enum {
        kExtra2BridgeMagic = 0x544D4532u, // "TME2"
        kExtra2BridgeVersion = 4u
    };

    enum Extra2Query {
        kE2CpuInStandby = 0u,
        kE2BreakTargetsActive = 1u,
        kE2DrillHudId = 2u,
        kE2ScenarioWantsDraw = 3u,
        kE2ScenarioPlateRows = 4u,
        kE2StageDiState = 5u,
        kE2SettingsModalOpen = 6u
    };

    enum Extra2SwapOp {
        kE2PrepareSwap = 0u,
        kE2RestoreSwap = 1u,
        kE2PostSwapDone = 2u,
        kE2StageLayoutChanged = 3u
    };

    struct Extra2Bridge {
        u32 abiMagic;
        u16 abiVersion;
        u16 abiSize;
        u32 moduleId; // REL ID of the loaded Training slot-2 family (XLAB/XSCN/XDRL/XCHR)
        // Lifecycle/frame callbacks called from extra/module.cpp:
        void (*onPreRender)(const game::MatchState& match);
        bool (*wantsRender2d)(const game::MatchState& match, bool modalUp, bool liveTrain);
        void (*onRender2d)(const game::MatchState& match, bool modalUp, bool liveTrain, u32 layer);
        void (*onFrame)();
        void (*onComboReset)();
        void (*onTimingAndPracticeDraw)(const game::MatchState& match);
        u32 (*onDrillHook)(u32 phase, gfPadStatus* pads);
        bool (*onCpuStep)(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32 lastButtons);
        void (*onSavedView)(main::Settings& out);
        void (*onSwapOp)(u32 op, const void* argA, const void* argB);
        u32 (*query)(u32 q, const void* arg);
        const char* (*creditsDesc)();
        // Training-only ExtraHooks slots merged into extra's live ExtraHooks table:
        bool (*alterRow)();
        void (*alterEdited)();
        bool (*characterLab)(int call);
        void (*comboDraw)(const game::MatchState& match);
        void (*scenarioCall)(int call);
        void (*olimarAction)(u32 action, u32 dpadHeld, u32 dpadPressed);
        const char* (*submenuSummary)(u8 targetPageId, char* buf, u32 cap);
        u32 (*creditsHook)(u32 op, const main::MenuPad* pad);
        const char* (*fighterTechName)();
        bool (*stageOptions)(int call);
        u32 (*settingsModal)(u32 op, const void* arg);
        void (*recordHudDraw)(const record::HudInfo& info);
        void (*codeMenuSync)();
        void (*labMenuStep)(int openPort, bool openStart);
        void (*trainingDamageStep)(const game::MatchState& match);
        u32 (*tmsOp)(u32 op, const void* req);
        void (*overlaysOp)(u32 op, bool live, const void* arg);
        u32 (*trainingControllerOp)(u32 op, u32 arg);
        bool (*fighterSwapRow)();
        void (*fighterSwapChanged)();
        void (*fighterSwapApply)();
        bool (*fighterSwapBusy)();
        u32 (*fighterSwapGrid)(u32 op, const main::MenuPad* pad);
        void (*drawPageOverlay)(u8 pageId, bool railMode);
        u32 (*fighterKitsInputOp)(u32 op, int entryId);
        void (*olimarWarpOp)(Fighter* olimar, u32 flags);
        int (*adaptiveBias)(int cpuPlayerNo, int list, bool inCounter, float opponentDist, bool commit);
        void (*adaptiveReset)();
    };

    // Exported from extra (called by extra2::attach / extra2::detach):
    bool registerExtra2(const Extra2Bridge* bridge);

#ifdef __MWERKS__
    // Implemented in src/extra/module.cpp (exported to Slot-2 modules):
    bool extra2CpuInStandby();
    bool extra2BreakTargetsActive();
    int extra2DrillHudActiveId();
    int extra2ScenarioPlateRows(const game::MatchState& match);
    void extra2SwapOp(u32 op, const void* argA = NULL, const void* argB = NULL);
    void extra2StageOptionsDiState(void* outState);
    void extra2OlimarWarp(Fighter* olimar, u32 flags);
#endif
}
}
