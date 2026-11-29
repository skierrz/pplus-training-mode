#pragma once

#include <types.h>

#include "shared/drill_session.h"
#include "shared/per_char_bests.h"

// Session bests on the SD card: two files written in turn ("bests-a.bin",
// "bests-b.bin") so an interrupted write leaves the previous copy intact
// (docs/files.md). Read once per session when the menu initializes the
// session; written on return after a match if any global or per-character
// best changed or a reset was requested.
namespace tm {
namespace menu {
namespace bests {
    // Ensures s.perCharPtr points to a live PerCharBests table (allocated once
    // in Heaps::Network on Wii so it persists across CSS <-> Match <-> CSS;
    // static on host). Returns the table or NULL if allocation failed.
    drills::PerCharBests* ensureTable(drills::Session& s);
    // A new session: the newest file's bests, each the better of the file's
    // and the session's (a blocking read at the scene change). Reads both
    // format v1 (global only) and format v2 (global + per-character).
    void load(drills::Session& s);
    // The list is back after a match: starts a v2 write if any best changed
    // or resetBestsPending is set.
    void save(drills::Session& s);
    // Clears all global and per-character bests in RAM and immediately starts
    // a zeroed v2 write to SD. Returns true if the write started.
    bool resetAndSave(drills::Session& s);
    // Once per rendered frame.
    void update();
    // Waits for a write in flight (the module is about to go).
    void detach();
}
}
}
