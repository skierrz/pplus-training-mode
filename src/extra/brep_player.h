#pragma once

#include <types.h>

struct gfPadStatus;

namespace tm {
namespace game {
    struct ReplayTakeoverCore;
}
namespace record {
    struct Input;
}
namespace extra {
    bool brepPlayerAttach(u8* settingsBlock);
    void brepPlayerDetach(u8* settingsBlock);
    bool brepPlayerActive();
    bool brepPlayerWatching();
    void brepPlayerSetWatching(bool watching);
    void brepPlayerRestorePads();
    const gfPadStatus* brepPlayerLivePads();
    void brepPlayerPostStep(game::ReplayTakeoverCore& core);
    u32 brepPlayerCurFrame();
    u32 brepPlayerTotalFrames();
    u8 brepPlayerPorts();
    u8 brepPlayerTakeoverAtLaunch();
    bool brepPlayerSaveCursor(u32& outFileOff, u32& outReplayIdx);
    bool brepPlayerRestoreCursor(u32 fileOff, u32 replayIdx);
    u16 brepPlayerFillOpponentSlice(int oppPlayer, u32 fromReplayIdx, u16 maxFrames);
    // True 4-port .brep Original Inputs streaming (0 extra heap, SD-safe per-frame step):
    bool brepPlayerStartMultiSlice(u32 startReplayIdx, u16 maxFrames);
    bool brepPlayerStepMultiSlice(u16 frameOff);
    bool brepPlayerReadSliceInput(int playerNo, record::Input& out);
    void brepPlayerStopMultiSlice();
}
}
