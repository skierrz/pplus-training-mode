#pragma once

#include <stddef.h>
#include <types.h>

#include "shared/block_layout.h"
#include "shared/interface.h"
#include "shared/version.h"

// Session handoff between the menu module and match/extra modules through the
// stub's settings block, kept until the game is switched off.
//
// `labChosen` records whether the user entered Training Lab from the CSS menu;
// `drill` and `best[]` are reserved slots for future P+ scenarios and skill
// drills (persisted by menu/bests_file.cpp).
namespace tm {
namespace drills {
    // Drill identifiers (0: none). Stable: they index best[].
    enum DrillId {
        kDrillNone = 0,
        kDrillLedgedash = 1,
        kDrillWavedash = 2,
        kDrillLCancel = 3,
        kDrillFloatDjc = 4,
        kDrillPowershield = 5,
        kDrillRar = 6,
        kDrillDacus = 7,
        kDrillBReverse = 8,
        // Additional drill and scenario best-slot IDs (stable SD layout)
        kDrillCancelSprint = 9,
        kDrillFlowCourse = 10,
        kDrillReactionLab = 11,
        kDrillTechchaseEscape = 12,
        kDrillRecoverySweetspot = 13,
        kDrillCrouchCancel = 14,
        kDrillSnakeRecovery = 15,
        // Slot 16 is occupied by scenario_presets_core.h (kTechBestSlot = 16).
        // Break the Targets drill best-slot ID (stable SD layout).
        kDrillBreakTargets = 17,
        kDrillFootstool = 18,
        kDrillItemTraining = 19,
        kDrillCharTraining = 20,
        kDrillIdCount = 21
    };

    // Additional stable slots in Session::best[32] / PerCharBests::val[32][56]
    // for scored scenarios and Training Lab / Combo Lab Max Combo.
    enum BestSlot {
        kBestSlotTechchase = 16,
        kBestSlotBreakTargets = 17,
        kBestSlotMaxCombo = 18,
        kBestSlotEdgeguard = 19,
        kBestSlotShieldDrop = 20,
        kBestSlotLedgetech = 21,
        kBestSlotSlideOff = 22,
        kBestSlotGrabDefense = 23,
        kBestSlotMultiHitSdi = 24,
        kBestSlotBreakTargets30 = 25,
        kBestSlotFootstool = 26,
        kBestSlotItemTraining = 27,
        kBestSlotRecovery = 28, // Edgeguard > Role: Defense (Recovery Practice)
        kBestSlotCharTraining = 29,
        kBestSlotTechchaseDefense = 30, // Techchase > Role: Defense
        kBestSlotCharTrainingAlt = 31,  // Dual-drill fighters (G&W Judge, ICs Belay, Lucas Magnet)
        kBestSlotUsedCount = 32
    };

    // Maps a DrillId to its persistent best slot (slots 18 & 19 are Max Combo
    // and Edgeguard, so Footstool & Item Training use slots 26 & 27).
    inline int drillBestSlot(int drill)
    {
        if (drill == kDrillFootstool)
        {
            return static_cast<int>(kBestSlotFootstool);
        }
        if (drill == kDrillItemTraining)
        {
            return static_cast<int>(kBestSlotItemTraining);
        }
        if (drill == kDrillCharTraining)
        {
            return static_cast<int>(kBestSlotCharTraining);
        }
        return drill;
    }

    enum PendingSequence {
        kPendingSeqNone = 0,
        kPendingSeqReplay = 1,
        kPendingSeqTraining = 2 // Back out of a launcher's replay list (menu/autoplay.h): Training again
    };

    enum {
        kSessionMagic = 0x544D444C, // "TMDL"
        kSessionVersion = 6,        // 2..5: drill/best/card; 6: perCharPtr + perCharCardSum + resetBestsPending
        kSessionSize = 104,
        kSessionOffset = block::kDrillSession,
        kBestSlots = 32,
        kLastModeValidBit = 0x8000u
    };

    inline u16 packLastMode(u8 page, u8 row)
    {
        return static_cast<u16>(kLastModeValidBit | ((static_cast<u16>(page) & 0x0Fu) << 8) | row);
    }

    inline bool unpackLastMode(u16 packed, u8& outPage, u8& outRow)
    {
        if ((packed & kLastModeValidBit) == 0u)
        {
            return false;
        }
        outPage = static_cast<u8>((packed >> 8) & 0x0Fu);
        outRow = static_cast<u8>(packed & 0xFFu);
        return true;
    }

    struct Session {
        u32 magic;      // kSessionMagic
        u8 version;     // kSessionVersion
        u8 labChosen;   // 1: the player chose Training Lab (or closed the list)
        u8 page;        // the page and row the list was left on
        u8 row;
        u16 drillsStarted;
        u8 drill;       // DrillId to run in the next Training match
        u8 drillRan;    // the match module started it
        u8 cardSlot;        // 0/1: which bests file holds cardSequence
        u8 cardNewer;       // 1: newest bests file on the card is a newer format (no writes this session)
        u8 pendingScenario; // extra::ScenarioId (1..10) armed from boot menu; 0 = none
        u8 matchRan;        // 1: a Training match ran; auto-reopen boot menu on return to CSS
        // Session overall best score per slot (0: none yet; higher is better).
        // Kept as max across fighters so legacy readers and summary cards always work.
        u16 best[kBestSlots];
        u32 cardSequence;      // of the newest bests file on the card (0: none)
        u32 cardSum;           // checksum of best[] as the card holds it
        u32 perCharPtr;        // Wii: 32-bit pointer to PerCharBests in Heaps::Network (0 if unallocated)
        u32 perCharCardSum;    // checksum of PerCharBests::val[][] as the card holds it
        u8 resetBestsPending;     // 1: mid-match Reset Personal Bests requested; menu flushes zeroed v2 save
        u8 perCharLoadIncomplete; // 1: v2 card loaded while PerCharBests alloc failed; do not overwrite card
        u8 swapAllowMask;         // bit i: mid-match Fighter Swap authorized for player slot i during active drill
        u8 pendingSequence;       // PendingSequence: 1 = redirect sqTraining exit directly into sqReplay
        u16 lastMode;             // packed last-launched Boot Menu (page, row); 0 = unset
        u16 cardLastMode;         // lastMode as currently persisted on SD
    };
    TM_STATIC_ASSERT(sizeof(Session) == kSessionSize, tm_drill_session_size);
    TM_STATIC_ASSERT(offsetof(Session, cardNewer) == 13, tm_drill_session_card_newer_offset);
    TM_STATIC_ASSERT(offsetof(Session, pendingScenario) == 14, tm_drill_session_pending_scenario_offset);
    TM_STATIC_ASSERT(offsetof(Session, matchRan) == 15, tm_drill_session_match_ran_offset);
    TM_STATIC_ASSERT(offsetof(Session, best) == 16, tm_drill_session_best_offset);
    TM_STATIC_ASSERT(offsetof(Session, cardSequence) == 80, tm_drill_session_card_seq_offset);
    TM_STATIC_ASSERT(offsetof(Session, cardSum) == 84, tm_drill_session_card_sum_offset);
    TM_STATIC_ASSERT(offsetof(Session, perCharPtr) == 88, tm_drill_session_per_char_ptr_offset);
    TM_STATIC_ASSERT(offsetof(Session, perCharCardSum) == 92, tm_drill_session_per_char_sum_offset);
    TM_STATIC_ASSERT(offsetof(Session, resetBestsPending) == 96, tm_drill_session_reset_bests_offset);
    TM_STATIC_ASSERT(offsetof(Session, swapAllowMask) == 98, tm_drill_session_swap_allow_offset);
    TM_STATIC_ASSERT(offsetof(Session, pendingSequence) == 99, tm_drill_session_pending_seq_offset);
    TM_STATIC_ASSERT(offsetof(Session, lastMode) == 100, tm_drill_session_last_mode_offset);
    TM_STATIC_ASSERT(offsetof(Session, cardLastMode) == 102, tm_drill_session_card_last_mode_offset);
    TM_STATIC_ASSERT(kSessionOffset + kSessionSize <= block::kDrillSessionEnd, tm_drill_session_in_its_range);
    TM_STATIC_ASSERT(static_cast<int>(kBestSlotUsedCount) <= static_cast<int>(kBestSlots), tm_drill_bests_fit);

    // Higher is better; 0 is "none yet".
    inline u16 betterBest(int id, u16 a, u16 b)
    {
        (void)id;
        if (a == 0 || b == 0)
        {
            return a != 0 ? a : b;
        }
        return a > b ? a : b;
    }

    // Break the Targets! scores are always multiples of 100 (100 * x1..x8).
    // Storing units of 100 in u16 slots gives a 6,553,500 ceiling without
    // changing the Session/PerCharBests binary layout.
    inline bool isBreakTargetsBestSlot(int slot)
    {
        return slot == kBestSlotBreakTargets || slot == kBestSlotBreakTargets30;
    }

    inline u16 packBreakTargetsBest(u32 score)
    {
        u32 scaled = score / 100u;
        return scaled > 65535u ? static_cast<u16>(65535u) : static_cast<u16>(scaled);
    }

    inline u32 unpackBestDisplayValue(int slot, u16 stored)
    {
        return isBreakTargetsBestSlot(slot) ? static_cast<u32>(stored) * 100u : static_cast<u32>(stored);
    }

    // The session in `block` if it holds one, else NULL.
    inline Session* sessionIn(u8* block)
    {
        if (block == NULL)
        {
            return NULL;
        }
        Session* s = reinterpret_cast<Session*>(block + kSessionOffset);
        return s->magic == kSessionMagic && s->version == kSessionVersion ? s : NULL;
    }
}
}
