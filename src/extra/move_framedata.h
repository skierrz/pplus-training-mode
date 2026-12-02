#pragma once

#include <types.h>

#include "extra/move_framedata_core.h"

class Fighter;

// On-demand Wii runtime wrapper over move_framedata_core.h.
// Reads a loaded fighter's resident ftData subaction tables via
// extraFtCommonData, animation frame count via soMotionModule / ResAnmChr,
// and paired LandingAir* subaction + ftParam landing lag safely via
// game::isRam. Zero heap allocation; all state lives in caller's MoveProfile.
namespace tm {
namespace extra {
    enum {
        kMoveSubactionInvalid = 0xFFFFu,
        kMoveMaxSubactions = 1024u
    };

    // Returns the number of subaction entries in `kind`'s resident ftData,
    // or 0 if not loaded / unreadable.
    u16 moveSubactionCount(int kind, int motionNumHint = 0);

    // Returns the subaction name string from ftData+0x00 (subactionFlags),
    // or NULL if unavailable.
    const char* moveSubactionName(int kind, u16 subId);

    // Returns the paired LandingAir* subaction index for an aerial subaction
    // (AttackAirN..Lw -> LandingAirN..Lw), or kMoveSubactionInvalid if none.
    u16 movePairedLandingSubaction(int kind, u16 subId);

    // Populates `out` for any subaction `subId` of an active `fighter` (given
    // its fighter `kind`) without executing the move. Reads animation length and
    // paired LandingAir* lag when available.
    bool moveBuildProfile(Fighter* fighter, int kind, u16 subId, MoveProfile& out);

    // Resolves `fighter` and `ftKind` from HUD slot `playerNo` (0..3) and
    // populates `out` for `subId` (passing kMoveSubactionInvalid decodes the
    // fighter's current active subaction).
    bool moveBuildProfileForPlayer(int playerNo, u16 subId, MoveProfile& out);
}
}
