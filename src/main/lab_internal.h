#pragma once

#include <types.h>

#include "main/extra.h"
#include "main/game/advantage.h"
#include "main/game/fighters.h"
#include "main/game/snapback_core.h"
#include "main/game/techniques.h"
#include "main/game/tracker.h"
#include "main/lab.h"
#include "main/ui/menu.h"

namespace tm {
namespace lab {
    enum {
        kPorts = iface::kPadCount, // 0-3 GameCube, 4-7 Wii
        kButtonA = 0x100,
        kButtonB = 0x200,
        kButtonX = 0x400,
        kButtonY = 0x800,
        kButtonZ = 0x10,
        kButtonL = 0x40,
        kButtonR = 0x20,
        kButtonStart = 0x1000,
        kDpadUp = 0x8,
        kDpadDown = 0x4,
        kDpadRight = 0x2,
        kDpadLeft = 0x1,
        kDpadAll = 0xF,
        kStickDeadZone = 40,
        kStickWaitMax = 60,
        kCStickWaitMax = 10,
        // Steps after Start in frame advance waiting for Training's pause.
        kStartWindow = 30,
        // Steps after Training's pause closes in frame advance with only the
        // gameplay tasks paused (its menu animates away, the camera returns).
        kCatchUp = 45,
        // aiInput button bits of the up and down taunts: ipPadButton's
        // MASK_APPEAL_HI and MASK_APPEAL_LW (lib/BrawlHeaders ip/input.h).
        // D-up read as 0x480 (MASK_APPEAL_HI with MASK_DIR_Hi), D-down as
        // 0x1000 (how and on what setup not recorded).
        kTauntUp = 0x400,
        kTauntDown = 0x1000,
        kTauntSide = (1 << 11) | (1 << 13) | (1 << 14),
        kAppealAll = (1 << 10) | (1 << 11) | (1 << 12) | (1 << 13) | (1 << 14)
    };
    static const u32 kAllButtons = 0xFFFFFFFFu;
    TM_STATIC_ASSERT(-kStickDeadZone < 0, tm_lab_stick_deadzone_signed);

    // Start while frame advance has the game stopped: Training's pause trigger
    // runs in a task and never sees it (observed; setup not recorded), and P+'s
    // pad read (freeze.cpp) makes it a "debug unpause" step with input ignored.
    // So the press is hidden until P+ is done, then the game gets a clean one.
    enum StartState {
        kStartIdle,
        kStartWait,   // Start hidden; waiting for P+'s unpause to pass
        kStartInject, // present one Start press next (system, then game pads)
        kStartAwait   // pressed; waiting for Training's pause to open
    };

    // What the players' controllers really do, before anything is hidden.
    typedef main::MenuPad Raw;

    // Key repeat per direction (adapted from ProjectPunch ui.cpp, MIT; see
    // THIRD_PARTY_NOTICES.md), using ui/style.h repeat timings.
    struct Repeat {
        u16 held;
    };

    // Per-match state zeroed together by attach() (owner/pausePort set to -1).
    struct MatchPadState {
        Raw sys[kPorts];
        Raw game[kPorts];
        u32 releaseMask[kPorts]; // buttons hidden until released
        const char* lastHint;
        Repeat repeat[4];
        Repeat cRepeat[2];
        u16 hold;
        u16 decrementHold;
        u8 stickWaitMask; // bit i: main stick hidden on port i until back to neutral
        u8 stickWaitTicks; // 60f failsafe so analog stick drift cannot lock out inputs forever
        u8 cStickWaitMask; // bit i: C-stick hidden on port i until back to neutral
        u8 cStickWaitTicks; // 10f debounce failsafe on auto-reset (60f on menu close)
        u8 upgradeNeutralMask; // bit i: port i reached neutral while v1 upgrade modal is open
        s8 owner;
        s8 pausePort;
        u8 startState;
        u8 startPort;
        u8 startTimer;
        u8 catchUp;
        u8 nextCatHold;
        u8 faNudgeHold;
        u8 faNudgePrev;
        bool nextCatUsedFast;
        bool open;
        // Opened with Start in the match (Start closes, B steps back on
        // subpages only, game held while open); else from Training's pause with Z.
        bool openStart;
        bool startInjectedSystem;
        bool wasPaused;
        bool diPickActive;
        s8 diPickSavedX;
        s8 diPickSavedY;
        bool diCstickLocked;
        s8 diCstickLockX;
        s8 diCstickLockY;
        // Exit was chosen and the game is ending the match (exitMatch): from
        // then until the module detaches every step runs and none is handed
        // over, the observers are off, savestates are refused and the pads
        // reach neither the game nor the lab.
        bool exiting;
    };

    struct LabNet {
        MatchPadState st;
        ui::MenuState menu;
        bool playerShieldHit[game::kMaxFighters][2];
        bool menuFresh; // the menu starts on its first row at the next open
        bool prevRan;
        bool fightersLogged;
        bool vsReadOnly;
        bool displayAttached;
        bool prevReplayAct;
        u8 comboResetGen;
        u16 onboardFrames;
        u32 systemCalls;
        u32 gameCalls;
        u32 frozenGameCalls;
        u32 advancedSteps;
        game::SnapbackPort snapback[4];
        u8 snapbackSteppedMask;
        s8 snapbackOutX[4];
        s8 snapbackOutY[4];
    };

    namespace detail {
        extern LabNet* s_net;

        LabNet* net();
        int firstPadPort(const Raw* raw, int which);
        u8 activeScenarioPreset();
        void onSettingsUpgraded();
        void clearMenuConfirm();
        void setDiPickState(MatchPadState& st, bool active, int labelKind = 0);

        void openMenu(int port, bool start);
        void latchReleaseWaits();
        void runMenu();
        void stepMenuHook(int openPort, bool openStart);

        void onAdvantage(const game::Advantage& r);
        void onTechnique(const game::Technique& t);
        void onTrackerFrame();
    }
}
}
