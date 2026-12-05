#pragma once

#include <types.h>

#include "main/record/record.h"
#include "main/record/slots.h"
#include "main/record/start_state.h"
#include "main/savestate/savestate.h"
#include "shared/telemetry.h"

namespace tm {
namespace record {
    enum Side { kHmn = 0, kCpu = 1 };
    enum Mode { kModeOff, kModeControl, kModeRecord, kModePlayback, kModeReRecord };
    enum Counter { kCounterOff, kCounterEnds, kCounterCpuHit, kCounterHmnHit, kCounterAnyHit };
    enum AutoRestore { kAutoOff, kAutoPlaybackEnds, kAutoCounter };
    enum Takeover { kTakeHmn, kTakeCpu, kTakeNone };
    enum Mirror { kMirrorOff, kMirrorOn, kMirrorRandom };

    enum {
        kAutoRestoreDelay = 24,
        kMessageFrames = 150,
        kPorts = 4,
        kModePlayers = 0x98,
        kPlayerSize = 0x5C,
        kPlayerState = 0x1,
        kPlayerController = 0x7,
        kStateHuman = 0,
        kStateCpu = 1
#if TM_TEST_TELEMETRY
        ,
        kTestMagic = 0x544D5243 // "TMRC"
#endif
    };

#if TM_TEST_TELEMETRY
    enum Request {
        kReqNone,
        kReqSaveOrRestore,
        kReqRestore,
        kReqDelete,
        kReqResave,
        kReqPrune,
        kReqCopySlot,
        kReqDeleteSlot,
        kReqHmnMode,
        kReqCpuMode,
        kReqSlot,
        kReqMirror
    };

    struct TestBlock {
        u32 magic;          // 0x00
        u32 request;        // 0x04
        u32 result;         // 0x08
        u32 pausedCalls;    // 0x0C
        u32 steps;          // 0x10
        u32 t[2];           // 0x14
        u32 flags;          // 0x1C
        u32 restores;       // 0x20
        u32 storage;        // 0x24
        u32 bytes;          // 0x28
        u16 start[2][6];    // 0x2C
        u16 end[2][6];      // 0x44
        u32 lossy;          // 0x5C
        u32 takeover[2];    // 0x60
        u32 loops;          // 0x68
        u32 held;           // 0x6C
        u32 playSlot[2];    // 0x70
        u32 stepT;          // 0x78
        u32 startFrame;     // 0x7C
        u32 rewinds;        // 0x80
        u32 rewound;        // 0x84
        u32 rewindTarget;   // 0x88
        u32 rewindTicks;    // 0x8C
        u32 rewindPasses;   // 0x90
        u32 refused;        // 0x94
        u16 startExt[2][6]; // 0x98
        u16 endExt[2][6];   // 0xB0
    };

    enum TestFlags {
        kFlagSaved = 0x1,
        kFlagHolding = 0x2,
        kFlagHmnCancelled = 0x4,
        kFlagCpuCancelled = 0x8,
        kFlagPadSwapped = 0x10,
        kFlagStorage = 0x20,
        kFlagMirrored = 0x40,
        kFlagHmnNeutral = 0x80,
        kFlagExact = 0x100,
        kFlagDetached = 0x200,
        kFlagSavePending = 0x400,
        kFlagMessage = 0x800,
        kFlagRecArmed = 0x1000
    };
#endif

    struct SideState {
        int player;
        bool cancelled;
        bool takenOver;
        bool counter;
        int playSlot;
        bool want;
        bool pass;
        bool neutral;
        Input out;
        int refused;
        bool fullLogged;
        bool pendingClear;
    };

    enum { kStorageTries = 600 };
    enum SaveKind { kSaveNone, kSaveNew, kSaveAgain, kSavePrune, kSaveImport };
    enum RewindPhase { kRewindNone, kRewindLoad, kRewindReplay };
    enum { kNoTake = 0xFFFFFFFF };

    struct ImportStart {
        bool pending;
        LitePlacement place[2];
    };

    namespace rec_detail {
#if TM_TEST_TELEMETRY
        extern TestBlock s_test;
        extern u32 s_rewindStart;
        extern bool s_testReqPending;
#endif
        extern SideState s_side[kSides];
        extern StartState* s_start;
        extern bool s_active;
        extern int s_storageTries;
        extern bool s_storageWanted;
        extern bool s_stepRan;
        extern u8 s_sidesRan;
        extern u32 s_t;
        extern bool s_restorePending;
        extern bool s_exact;
        extern int s_savePending;
        extern bool s_detached;
        extern bool s_holding;
        extern bool s_recArmed;
        extern bool s_mirrored;
        extern bool s_swapPad;
        extern bool s_hmnNeutral;
        extern u32 s_hadInputs[kSides];
        extern const char* s_message;
        extern int s_messageTimer;
        extern int s_rewind;
        extern u32 s_rewindTarget;
        extern bool s_faAnchor;
        extern bool s_faAnchorPending;
        extern bool s_faAnchorFailed;
        extern u32 s_logged[kSides];
        extern bool s_looped;
        extern ImportStart s_import;

        // Defined in record.cpp:
        void clearQuickMarks();
        void clearFaAnchor(bool clearFailed);
        void message(const char* text);
        int sideMode(int side);
        bool controlledByActive();
        bool recordingMode(int m);
        bool playingMode(int m);
        int mode(int side);
        void loadChances(int side, u8 out[kSlotCount]);
        void storeChances(int side, const u8 in[kSlotCount]);
        u32 slotMask(int side);
        void resolveSlots(bool randomOnly = false);
        void restartSides();
        void armRecordingIfNeeded();
        void resetRun();
        u32 nextFrame();
        void requestRestore(const char* why);
        void releaseAllSides(int why);
        void syncController(bool loaded);
        void updateChances();
        void startDamages(bool put);
        void updateTest();

        // Defined in record_menu.cpp:
        void clearSlots();
        void resetRows();

        // Defined in record_rewind.cpp:
        void forgetFrames();
        void burst();
        void rewound();
    }
}
}
