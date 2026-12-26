#pragma once

#include <stddef.h>
#include <types.h>

#include "extra/auto_fade.h"
#include "extra/kb_solver_core.h"
#include "extra/move_framedata.h"
#include "extra/scenario_presets.h"
#include "extra/scenario_presets_core.h"
#include "extra/slideoff_grab_eval.h"
#include "extra/techchase_defense_core.h"
#include "main/game/fighters.h"
#include "main/ui/pages/scenarios.h"
#include "shared/telemetry.h"

class Fighter;
class Stage;

namespace tm {
namespace extra {
    enum {
#if TM_TEST_TELEMETRY
        kScenarioDebugMagic = 0x544D5343, // "TMSC"
#endif
        kHitstunBasicId = 0x10000038,     // LA-Basic[0x38] hitstun
        kLaBitRebirthDesc = 0x12000001,   // LA-Bit[1]: Rebirth descending
        kLaBitRebirthNoInv = 0x12000023,  // LA-Bit[35]: skip Rebirth lift & exit invuln
        kRaBasicRebirthWait = 0x20000002, // RA-Basic[2]: Rebirth wait timer
        kRaBasicRebirthEf = 0x20000003,   // RA-Basic[3]: EfID 0x62 revival platform handle
        kRaFloatRebirthX0 = 0x21000004,   // RA-Float[4..7]: Rebirth Bezier start/end coords
        kRaBitRebirthDone = 0x22000010,   // RA-Bit[16]: Rebirth descent finished
        kKineticListOff = 0x14,           // soKineticModule -> energy list (cpu/view.cpp)
        kDamageEnergySlot = 0x4C,         // damage kinetic energy slot (cpu/view.cpp)
        kEnergySpeedOff = 0x08            // Vec2f speed inside energy
    };

#if TM_TEST_TELEMETRY
    struct ScenarioDebugBlock {
        u32 magic;                // +0x00: kScenarioDebugMagic
        u32 frame;                // +0x04
        u32 scratchAddr;          // +0x08: ScenarioMenuState in ui::menuScratch()
        u32 resetCount;           // +0x0C
        u32 completionCount;      // +0x10
        u32 sdiHitCount;          // +0x14
        u32 sdiHitlagFrames;      // +0x18
        u32 grabEscapeFrames;     // +0x1C
        u32 shieldHitCount;       // +0x20
        float hmnSpawnX;          // +0x24
        float hmnSpawnY;          // +0x28
        float cpuSpawnX;          // +0x2C
        float cpuSpawnY;          // +0x30
        float sdiDispX;           // +0x34
        float sdiDispY;           // +0x38
        u8 activePreset;          // +0x3C
        u8 hasPlatform;           // +0x3D
        u8 snapshotActive;        // +0x3E
        u8 sdiEscaped;            // +0x3F
        u8 lastCorrectWritten[2]; // +0x40..0x41 (0=HMN, 1=CPU)
        u8 observedCorrect[2];    // +0x42..0x43 (0=HMN, 1=CPU)
        u8 restorePending[2];     // +0x44..0x45
        u8 sawShieldDrop;         // +0x46
        u8 sawWallTech;           // +0x47
        u8 sawSlideOff;           // +0x48
        u8 sawGrabEscape;         // +0x49
        u8 autoReset;             // +0x4A
        u8 side;                  // +0x4B
        u8 multiHitMove;          // +0x4C
        u8 resolvedMultiHit;      // +0x4D
        u8 resolvedPlatformSlot;  // +0x4E
        u8 resolvedLedgetechAtk;  // +0x4F
    };
    TM_STATIC_ASSERT(sizeof(ScenarioDebugBlock) == 0x50, tm_scenario_debug_block_size);
#endif

    struct ScenarioNet {
        ScenarioState state;
        ScenarioCpuState cpuState;
        SlideOffTimingEval slideEval;
        ScenarioStepInput scratchIn;
        ScenarioStepAction scratchAct;
#if TM_TEST_TELEMETRY
        ScenarioDebugBlock debug;
#endif
        u8 sdSameXFrames;
        s8 sdLastXSign;
        u8 sdInGuard;
        u8 sdFromDash;
        u8 sdGuardFrames;
        s16 sdPrevStatus;
        bool revivalActive;
        s8 revivalPlayer;
        bool cpuMotionFrozen;
        bool cpuKineticFrozen;
        u8 cpuHoldActiveFrames;
        u8 nanaHiddenMask;
        float cpuFreezeX;
        float cpuFreezeY;
        bool slidePassDisabled;
        bool dropIntangActive;
        u8 ledgetechWallWarnMask;
        bool pendingRevivalExit;
        bool fromBootMenu;
        u8 techFlashFrames;
        s8 spacingOffset;
        u8 prevHintPreset;
        u8 prevHintRole;
        u16 shortcutHintTimer;
        u32 hintArmResetCount;
        u32 hintArmCompletions;
        // Techchase custom spot placement mode (0 = none, 1 = Move CPU, 2 = Move HMN).
        u8 tcPlaceMode;
        u8 tcPlaceGuard;
        u32 tcPrevButtons;
        Stage* tcCustomStage;
        Stage* egCustomStage;
        // Techchase > Role: Defense runtime state (extra_scen).
        TechchaseDefState tcdState;
        TechchaseDefInput tcdScratchIn;
        TechchaseDefOutput tcdOut;
        u8 tcdLaunchApplied;
        u8 tcdActive;
        // Crouch Cancel live Cutoff Read cache (MoveProfile kept off PPC stack).
        MoveProfile ccScratchProf;
        s16 ccCacheHmnKind;
        s16 ccCacheCpuKind;
        u8 ccCacheAtk;
        u8 ccCacheValid;
        u8 ccCachePct;
        // Crouch Cancel live attack capsule reach cache (per fighter + attack).
        s16 ccMeasFtKind;
        u8 ccMeasAtk;
        bool ccMeasValid;
        bool ccSwingActive;
        float ccSwingStartX;
        float ccSwingLr;
        float ccMeasXMin;
        float ccMeasXMax;
        // Ledgetech live capsule reach calibration for Custom preset.
        s16 ltMeasFtKind;
        u8 ltMeasAtk;
        bool ltMeasValid;
        bool ltSwingActive;
        float ltSwingOriginX;
        float ltSwingOutward;
        float ltPocketXMin;
        float ltPocketXMax;
        float ltMeasInset;
        bool lucasOffenseForced;
        bool hmnPreGrabLocked;
        bool swapSuspended;
        ui::pages::ScenarioAuxMenuState savedAux;
        bool hasSavedAux;
        u8 savedEdgeguardTdi;
        bool hasSavedEdgeguardTdi;
        s16 lastSyncedSdiFtKind;
        bool sdiPresetSwapPending;
        // Live SDI survival-border % cache (Lucas / Squirtle single-hit U-Smashes).
        s16 sdiSurvCacheHmnKind;
        u8 sdiSurvCacheRt;
        u8 sdiSurvCacheLen;
        u8 sdiSurvCachePct;
        u8 sdiSurvCacheValid;
        float sdiSurvCacheTopY;
    };

    enum RestoreRuntimeMode {
        kRestoreSaveOnly = 0,
        kRestoreNormal = 1,
        kRestoreUnconditional = 2
    };

    namespace scen_detail {
        extern ScenarioNet* s_net;
        extern s8 s_placedPlayer[2];
        extern bool s_wasPaused;
        extern bool s_resumeFromPause;

        void readMenuConfigInto(ScenarioConfig& out);
        void syncDebugBlock(Fighter* hmn, Fighter* cpu);
        bool findPlayerRef(const game::FighterRef* refs, int n, int playerNo, game::FighterRef& out);
        void applyBothPercents(bool hmn, bool cpu);
        void resetComboCounterHud();
        void resetSdTrack(ScenarioNet* net);
        void resetScenarioAndCpu(ScenarioNet* net);
        void syncScenarioGuards(const ScenarioNet* net, u8 preset);
        void applyConfigAndPercents(ScenarioState& st, const ScenarioConfig* optCfg);
        void restoreRuntimeMods(int mode = kRestoreNormal);
        void clearTechchaseCustom(ScenarioNet* net, bool resetPosToGround);
        bool pinTechchaseSpot(ScenarioNet* net, u8 whichSide); // 0 = both, 1 = CPU only, 2 = HMN only
        void clearEdgeguardCustom(ScenarioNet* net);
        bool saveEdgeguardHmnSpot(ScenarioNet* net);
        const char* spStr(int idx);
    }
}
}
