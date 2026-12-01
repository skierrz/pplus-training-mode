#pragma once

#include <types.h>

// Counter actions as small input scripts: buttons and stick per step, each
// step held for a number of frames or until the fighter reaches a state,
// played from the frame the action starts. Each list (ground, air, shield)
// is one table indexed like its menu row's labels; a new action is one more
// entry plus its label.
namespace tm {
namespace cpu {
    // How a step's stick x is meant.
    enum StickRef {
        kRefAbs,     // as written: +x right
        kRefToward,  // +x toward the opponent
        kRefForward, // +x the way the fighter faces
        kRefAway,    // +x away from the opponent
        kRefRandom   // toward or away, chosen once per script
    };

    // What a step waits for: it is held until this is true (at most
    // `frames` frames), then the next step plays on the same frame.
    enum StepUntil {
        kUntilNone,    // held exactly `frames` frames
        kUntilAir,     // airborne
        kUntilTakeoff, // the coming frame leaves the jump squat (the next
                       // step lands on the first airborne frame)
        kUntilDash,    // in an initial dash
        kUntilFalling, // airborne and no longer rising
        kUntilJumped,  // in a jump (aerial jump included)
        kUntilSpecial, // in a special (a fighter's own status)
        kUntilFastfall // falling faster than a frame before by a fastfall's jump
    };

    struct Step {
        u16 buttons;
        s8 x, y;   // percent of a full stick push
        u8 ref;    // StickRef
        u8 frames; // frames to hold the step (0 ends the script)
        u8 until;  // StepUntil
        u8 reserved;
    };

    enum ActionFlags {
        // Taken once its steps are written: a wiggle ends in Fall, so no
        // status change can confirm it.
        kEndsWithSteps = 0x2,
        // Only for characters that have the technique (fitsKind): Ness's,
        // Lucas's and Mewtwo's double jump cancel, Peach's, Ganondorf's and
        // Mewtwo's float. Others take it as None.
        kForDjc = 0x8,
        kForFloat = 0x10,
        // Needs an aerial jump left; without one, wiggles out of tumble or
        // does nothing instead of retrying X.
        kNeedsJump = 0x20,
        // Timed SHFFL (short hop + aerial + fastfall) and FFL (air aerial +
        // fastfall) actions expanded using CpuOptions::shfflTiming.
        kForShffl = 0x40,
        kForFfl = 0x80
    };

    struct Action {
        const Step* steps; // ends with a step of 0 frames
        u16 flags;
        // Play Slot N: 1-6 plays the CPU's recording slot N instead of steps
        // (see options.h).
        u16 playSlot;
    };

    enum ActionList { kListGround, kListAir, kListShield, kListCount };

    // Canonical counter list indices (1:1 with actions.cpp tables and
    // ui/pages/cpu_options.cpp choice labels).
    enum GroundActionIndex {
        kGroundNone = 0,
        kGroundSpotdodge = 1,
        kGroundShield = 2,
        kGroundGrab = 3,
        kGroundUpB = 4,
        kGroundSideBToward = 5,
        kGroundDownB = 6,
        kGroundNeutralB = 7,
        kGroundUSmash = 8,
        kGroundDSmash = 9,
        kGroundFSmash = 10,
        kGroundRollAway = 11,
        kGroundRollToward = 12,
        kGroundJab = 13,
        kGroundFTilt = 14,
        kGroundUTilt = 15,
        kGroundDTilt = 16,
        kGroundDashAttack = 17,
        kGroundShortHop = 18,
        kGroundFullHop = 19,
        kGroundWavedashAway = 20,
        kGroundWavedashToward = 21,
        kGroundWavedashDown = 22,
        kGroundDashback = 23,
        kGroundDashThrough = 24,
        kGroundSlot1 = 25,
        kGroundPlayRandomSlot = 31,
        kGroundSideBAway = 32,
        kGroundRollRandom = 33,
        kGroundShNair = 34,
        kGroundRandomCustom = 39,
        kGroundRandom = 40,
        kGroundDjcNair = 41,
        kGroundFloatNair = 46,
        kGroundShfflNair = 51,
        kGroundCustomPool = 56,
        kGroundSlot7 = 57,
        kGroundActionCount = 63
    };

    enum AirActionIndex {
        kAirNone = 0,
        kAirAirdodge = 1,
        kAirJumpAway = 2,
        kAirJumpToward = 3,
        kAirJumpNeutral = 4,
        kAirUpBAway = 5,
        kAirUpBToward = 6,
        kAirNeutralB = 7,
        kAirSideBAway = 8,
        kAirSideBToward = 9,
        kAirDownB = 10,
        kAirNair = 11,
        kAirFair = 12,
        kAirBair = 13,
        kAirUair = 14,
        kAirDair = 15,
        kAirTumbleFastfall = 16,
        kAirWiggleFastfall = 17,
        kAirSlot1 = 18,
        kAirPlayRandomSlot = 24,
        kAirRandomCustom = 25,
        kAirRandom = 26,
        kAirFflNair = 27,
        kAirCustomPool = 32,
        kAirSlot7 = 33,
        kAirActionCount = 39
    };

    enum ShieldActionIndex {
        kShieldNone = 0,
        kShieldGrab = 1,
        kShieldShortHop = 2,
        kShieldFullHop = 3,
        kShieldSpotdodge = 4,
        kShieldRollAway = 5,
        kShieldRollToward = 6,
        kShieldUpB = 7,
        kShieldSideBAway = 8,
        kShieldSideBToward = 9,
        kShieldDownB = 10,
        kShieldNeutralB = 11,
        kShieldUSmash = 12,
        kShieldShNair = 13,
        kShieldShFair = 14,
        kShieldShBair = 15,
        kShieldShUair = 16,
        kShieldShDair = 17,
        kShieldWavedashAway = 18,
        kShieldSlot1 = 19,
        kShieldPlayRandomSlot = 25,
        kShieldWavedashToward = 26,
        kShieldWavedashDown = 27,
        kShieldRollRandom = 28,
        kShieldRandomCustom = 29,
        kShieldRandom = 30,
        kShieldDjcNair = 31,
        kShieldFloatNair = 36,
        kShieldShfflNair = 41,
        kShieldCustomPool = 46,
        kShieldSlot7 = 47,
        kShieldActionCount = 53
    };

    // What an index of a list stands for.
    enum ActionKind {
        kActionNone,
        kActionScript,
        kActionRandom,
        kActionRandomAdvanced,
        kActionPlaySlot,      // Play Slot 1-12
        kActionPlayRandomSlot, // Play Random Slot
        kActionCustomPool     // User-selected bitmask subset (CpuTables::poolBits)
    };

    int actionKind(int list, int index);
    enum { kKindAny = -2 };
    // Action `index` of a list for fighter kind `kind` (ftKind), or NULL if
    // none or `kind` lacks its technique. kKindAny skips the fighter check.
    const Action* actionFor(int list, int index, int kind);
    // Action `index` of a list, or NULL if it has no script and plays no
    // recording slot.
    inline const Action* action(int list, int index)
    {
        return actionFor(list, index, kKindAny);
    }
    int actionCount(int list);
    // Index of the "Custom Pool" choice in `list`.
    int customPoolIndex(int list);
    // An index from the Random action pool of a list, picked with `roll`.
    int randomAction(int list, u32 roll);
    // Seeds `bits[8]` with the curated default subset for `list`.
    void poolDefaults(int list, u8 bits[8]);
    // Clears any bits in `bits[8]` that do not name a concrete script/slot
    // action (preserving bit 0, which stands for Nothing / Wait).
    void poolSanitize(int list, u8 bits[8]);
    // Picks a concrete action (or 0 when bit 0 is enabled and rolled) from
    // `bits[8]` valid for `kind` (ftKind), or 0 if empty.
    int randomPoolAction(int list, const u8 bits[8], int kind, u32 roll);
    // False if `a` is for characters with a technique fighter kind `kind`
    // (ftKind) lacks.
    bool fitsKind(const Action* a, int kind);
    // The short hop script (the Jump behavior).
    const Step* shortHop();
    // One-frame sideways wiggle out of tumble (kEndsWithSteps).
    const Action* wiggleOut();
#ifdef __MWERKS__
    void actionsAttach();
    void actionsDetach();
#endif
}
}
