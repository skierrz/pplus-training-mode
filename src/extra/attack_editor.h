#pragma once

#include <types.h>

#include "extra/attack_editor_core.h"

// Runtime backend for Ripple's In-Game Attack Stat Editor.
// Allocates its ~7.2 KiB working state in Heaps::Network, binds to a resident
// fighter Fit*.pac via g_ftCommonDataAccesser, guards every mutation and
// rollback against freed/swapped .pac pointers, and restores every patched
// MEM2 argument unconditionally before fighter swap or match detach.
namespace tm {
namespace extra {
    void attackEditorAttach();
    void attackEditorDetach();
    void attackEditorPrepareSwap();

    // Binds to fighter `ftKind`'s resident Fit*.pac. If already bound to a
    // different fighter with dirty patches, restores those patches first.
    bool attackEditorBindFighter(int ftKind, int motionNumHint = 0);
    int attackEditorBoundFighter();
    u16 attackEditorSubactionCount();
    const char* attackEditorSubactionName(u16 subId);

    // Scans `subId`'s main PSA script for 0x06000D00 / 0x06150F00 hitboxes.
    int attackEditorScanSubaction(u16 subId, HitboxRef* out, int maxOut);
    bool attackEditorDecodeHitbox(const HitboxRef& ref, HitboxStats& out);

    // Live MEM2 edit, Undo / Redo, Move Reset, and Full Rollback APIs.
    AtkResult attackEditorPatchInt(const HitboxRef& ref, AtkField field, s32 value, bool allowOverrideVar = false);
    AtkResult attackEditorPatchFloat(const HitboxRef& ref, AtkField field, float value, bool allowOverrideVar = false);
    bool attackEditorUndo();
    bool attackEditorRedo();
    int attackEditorResetMove(u16 subId);
    int attackEditorResetAll();
    u16 attackEditorDirtyCount();
    u16 attackEditorMoveDirtyCount(u16 subId);
    bool attackEditorFieldDirty(const HitboxRef& ref, AtkField field);

    // Headless [ATKDIFF] formatter and OSReport logger.
    int attackEditorFormatDiff(const char* fighterName, char* out, int outSize);
    void attackEditorLogDiff(const char* fighterName);
}
}
