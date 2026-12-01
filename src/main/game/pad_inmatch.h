#pragma once

#include <types.h>

#include "shared/game/pad_bits.h"

struct gfPadStatus;

// Per-controller-type in-match button maps for GameCube (0) and Wii
// controllers (Classic 1, sideways Wii Remote 2, Remote + Nunchuk 3).
// Tables and shared pad helpers live in pad_inmatch.cpp so match module TUs
// share one copy.
namespace tm {
namespace game {
    enum {
        kPadTypeGcc = 0u,
        kPadTypeClassic = 1u,
        kPadTypeWiimote = 2u,
        kPadTypeNunchuk = 3u
    };

    struct InMatchPad {
        u32 start;       // Start / + (common + extended bits)
        u32 pauseLab;    // Z in Pause / jump to Training Menu
        u32 fastRepeat;  // Lab menu fast key repeat
        u32 prevCat;     // Lab menu previous category / tab
        u32 nextCat;     // Lab menu next category / tab
        u32 resetOpt;    // Lab menu 1-tap reset highlighted option to default
        u32 resetPage;   // Lab menu 2-tap reset current page to defaults
        u32 advance[5];  // main::AdvanceButton: L, Z, X, Y, R
    };

    inline bool hasAnalogTriggers(u32 controllerType)
    {
        return controllerType <= kPadTypeClassic; // GCC (0) and WII_CLASSIC (1)
    }

    const InMatchPad& inMatchPad(u32 controllerType);
    const char* pauseHint(u32 controllerType);
    // isDecrement == false: main::AdvanceButton; true: main::DecrementButton.
    u32 faButtonBits(u32 controllerType, u8 button, bool isDecrement);
    bool padConnectedInMatch(int port, const gfPadStatus& pad);
    int playerPort(int playerNo);
    void clearPadBits(gfPadStatus& pad, u32 mask);

    // Sideways Wii Remote uses its D-Pad for movement, so D-Pad hotkeys are
    // gated on holding `-` while `-` is not bound to Frame Advance.
    inline bool dpadModifierReady(u32 controllerType, u32 held, bool allowMinus)
    {
        return controllerType != kPadTypeWiimote || (allowMinus && (held & kPadWiiMinus) != 0u);
    }

    // Per-controller chord modifier bit for combo/mode hotkeys (never raw kPadL
    // on Sideways Wiimote, where B aliases kPadL).
    inline u32 hotkeyModifierBit(u32 controllerType)
    {
        return controllerType == kPadTypeWiimote ? static_cast<u32>(kPadWiiMinus)
                                                 : inMatchPad(controllerType).prevCat;
    }

    // True when a shoulder/chord modifier is held that should block bare D-Pad
    // drill shortcuts (GCC/Classic L/R, Sideways B/R, Nunchuk C/Z).
    inline bool bareDpadBlockedByModifier(u32 controllerType, u32 held)
    {
        if (controllerType == kPadTypeNunchuk)
        {
            return (held & (kPadNunchukC | kPadZ)) != 0u;
        }
        return (held & (kPadL | kPadR)) != 0u;
    }

    // True when L+R chord for P+'s Code Menu is held on an analog-trigger pad.
    inline bool codeMenuChordHeld(u32 controllerType, u32 held)
    {
        return hasAnalogTriggers(controllerType) && (held & (kPadL | kPadR)) == (kPadL | kPadR);
    }

    // Button mask to strip for bound D-Pad directions; on Sideways Wiimote
    // fighter-pad paths also strips `-` while any bound D-Pad direction is held.
    inline u32 dpadHideMask(u32 controllerType, u32 curHeld, u32 dpadBits, bool allowMinus, bool fighterPad)
    {
        if (dpadBits == 0u || !dpadModifierReady(controllerType, curHeld, allowMinus))
        {
            return 0u;
        }
        u32 mask = dpadBits;
        if (fighterPad && controllerType == kPadTypeWiimote && (curHeld & dpadBits) != 0u)
        {
            mask |= kPadWiiMinus;
        }
        return mask;
    }

    // Sideways Wiimote `-` maps to taunt (kAppealAll) in fighter input.
    inline bool shouldStripWiiAppeal(u32 controllerType, u32 held, bool allowMinus)
    {
        return controllerType == kPadTypeWiimote && allowMinus && (held & kPadWiiMinus) != 0u;
    }
}
}
