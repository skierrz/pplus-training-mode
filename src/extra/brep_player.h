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
    bool brepPlayerActive();
    bool brepPlayerWatching();
    void brepPlayerSetWatching(bool watching);
    void brepPlayerRestorePads();
    const gfPadStatus* brepPlayerLivePads();
    void brepPlayerPostStep(game::ReplayTakeoverCore& core);
    u32 brepPlayerCurFrame();
    void brepPlayerLoadTimeline(game::ReplayTakeoverCore& core);
    u8 brepPlayerPorts();
    u8 brepPlayerTakeoverAtLaunch();
    const u8* brepPlayerTakeoverLayout(int targetPlayer);
    bool brepPlayerSaveCursor(u32& outFileOff, u32& outReplayIdx);
    bool brepPlayerRestoreCursor(u32 fileOff, u32 replayIdx);
    u16 brepPlayerFillOpponentSlice(int oppPlayer, u32 fromReplayIdx, u16 maxFrames);
}
}
