#pragma once

#include <types.h>

struct gfPadStatus;

namespace tm {
namespace game {
    struct ReplayTakeoverCore;
}
namespace extra {
    bool brepPlayerAttach(u8* settingsBlock);
    void brepPlayerDetach(u8* settingsBlock);
    void brepPlayerDiscardOrphan(u8* settingsBlock);
    bool brepPlayerActive();
    bool brepPlayerWatching();
    void brepPlayerSetWatching(bool watching);
    void brepPlayerAfterUpdateGame();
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
}
}
