#pragma once

#include <types.h>

#include "main/game/match.h"
#include "main/savestate/tms_format.h"
#include "shared/interface.h"

struct gfPadStatus;

// Savestates for Training matches: one slot, saved and loaded at the top of
// the main loop (the system pads callback, before anything else of ours),
// from the D-pad (hold right to save, left to load) or the lab menu.
// Preconditions: docs/internals.md, "Savestate preconditions".
namespace tm {
namespace savestate {
    void attach(bool replaySession = false);
    // Frees the slot; must run before the scene ends.
    void detach();

    // From the stub's pad hooks, before the lab sees the pads.
    void onPads(u32 phase, gfPadStatus* pads);
    // From the stub's fighter-input hook, after the CPU driver.
    void onFighterInput(const iface::FighterInput* call);
    // From the render hook, before the lab draws: the save's screen flash.
    void onRender(const game::MatchState& match);

    // Lab menu / Combo Lab actions: carried out the next time the match runs unpaused.
    void requestSave();
    void requestLoad();
    // True when a user-saved quick savestate (D-pad Right / Save State) is valid
    // in the currently selected quick slot.
    bool hasQuickState();
    // Multi-slot bank control (default selected slot = 0 on attach/resetForSwap;
    // D-pad Left/Right, requestSave(), requestLoad(), and hasQuickState()
    // operate on the currently selected slot).
    bool selectSlot(int slot);
    int selectedSlot();
    int slotCount();
    bool slotHasState(int slot);
    // True when `slot` holds any loadable state (manual save or match-start auto-save).
    bool slotReady(int slot);
    // Persistent SD savestate I/O for /Project+/tm/slot<N>.tms (1-based N = slot + 1).
    TmsResult slotSdOp(int slot, bool load);
    inline TmsResult saveSlotToSd(int slot) { return slotSdOp(slot, false); }
    inline TmsResult loadSlotFromSd(int slot) { return slotSdOp(slot, true); }
#ifndef __MWERKS__
    const char* tmsResultMessage(TmsResult r);
#endif
    // Pure Savestate RNG re-seed policy helpers (Recordings & direct Replay loads stay deterministic).
    inline bool shouldReseedRngOnLoad(int slot, bool direct, u8 savestateRngSetting)
    {
        return slot != 8 && !direct && savestateRngSetting != 0u;
    }
    inline u32 mixFreshRngSeed(u32 prevSeed, u32 entropy, u32 salt)
    {
        u32 v = (prevSeed ^ entropy ^ salt) * 1664525u + 1013904223u;
        v ^= (v >> 16);
        if (v == 0u || v == prevSeed)
        {
            v = (prevSeed ^ 0x9E3779B9u ^ salt) | 1u;
        }
        return v;
    }
    // D-pad bits currently bound to Load State / Save State (0 when menu/drill active).
    u32 boundBits();
    // Raw unhidden system-pad held bits captured before savestate::hide() strips D-Left/D-Right.
    u32 rawSystemHeld(int port);
    // Inactive opt-in seam for curated modes that disallow quick savestate
    // save/load during an active run (false by default; reset on attach/detach).
    void setModeBlocked(bool blocked);
    bool modeBlocked();

    // The recording's start state (Save / Restore Positions), in its own
    // slot: at the next top of the main loop, before that pass's quick state
    // requests. The listener gets every outcome, and for a refusal whether it
    // passes (paused, busy, files loading) or not (more than two fighters, no
    // room, another match).
    enum Event { kEventSaved, kEventLoaded, kEventRefused };
    typedef void (*Listener)(int slot, int event, bool passing, const char* why);
    // The recording code listens to both slots (snapshot.h kSlot*).
    void setListener(Listener listener);
    // `feedback`: play the save or load confirmation sound; false stays silent.
    // `allowEvict`: when false (silent freeplay FA anchor), refuse rather than evicting user quick slots.
    void requestRecordingSave(bool feedback = false, bool allowEvict = true);
    void requestRecordingLoad(bool feedback = false, bool skipRandom = false);
    bool recordingStateValid();
    void dropRecordingState();
    // True while gfFileIOManager has pending async file requests.
    bool loadingFiles();
    // True when a completed m_queue2 gfFileIORequest (+0x17: 0x20 ioDone,
    // 0x02 syncWithReplay, 0x01 replayApproved; RSBE01 0x800228C8 / 0x80023114)
    // is parked awaiting a recorded replay CRC event with zero active I/O.
    inline bool isReplayParkedFileRequest(u8 flags17)
    {
        return (flags17 & 0x23u) == 0x22u;
    }
    // Synchronous quiet save/restore into a specific slot (used by Replay
    // Takeover rolling keyframes, Method B2 capture, and Return-to-Watch).
    bool captureDirect(int slot);
    bool restoreDirect(int slot);
    void dropDirectSlot(int slot);
    // Mid-match fighter swap: drops all savestate slots (freeing spare heaps)
    // and re-arms the automatic match-start savestate once the swap settles.
    void resetForSwap();
}
}
