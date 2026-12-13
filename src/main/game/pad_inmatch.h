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
        kPadTypeNunchuk = 3u,
        // P+ 3.2.1b analog trigger constants (ButtonPresses.asm):
        // GCC caps analog shield at 150 with 0.30f light-press threshold 45;
        // Wii Classic caps at 190 with 0.30f light-press threshold 57.
        kAnalogThreshGcc = 45u,
        kAnalogThreshClassic = 57u,
        kAnalogMaxGcc = 150u,
        kAnalogMaxClassic = 190u
    };

    struct InMatchPad {
        u32 start;       // Start / + (common + extended bits)
        u32 pauseLab;    // Z in Pause / Start -> Z curated quick retry
        u32 fastRepeat;  // Lab menu fast key repeat / Hold R +/-10
        u32 prevCat;     // Top Tabs previous tab (and hotkey chord modifier)
        u32 nextCat;     // Top Tabs next tab
        u32 advance[5];  // main::AdvanceButton: L, Z, X, Y, R
    };

    inline bool hasAnalogTriggers(u32 controllerType)
    {
        return controllerType <= kPadTypeClassic; // GCC (0) and WII_CLASSIC (1)
    }

    inline u8 analogTriggerThreshold(u32 controllerType)
    {
        return controllerType == kPadTypeClassic
                   ? static_cast<u8>(kAnalogThreshClassic)
                   : (controllerType == kPadTypeGcc ? static_cast<u8>(kAnalogThreshGcc) : static_cast<u8>(0u));
    }

    inline u8 analogTriggerMax(u32 controllerType)
    {
        return controllerType == kPadTypeClassic
                   ? static_cast<u8>(kAnalogMaxClassic)
                   : (controllerType == kPadTypeGcc ? static_cast<u8>(kAnalogMaxGcc) : static_cast<u8>(0u));
    }

    inline bool analogTriggerHeld(u32 controllerType, u8 rawAnalog)
    {
        return hasAnalogTriggers(controllerType) && rawAnalog >= analogTriggerThreshold(controllerType);
    }

    // True when a post-hiding pad shows live gameplay input that should take
    // over recording playback or release Recording > Start Paused. Runs after
    // savestate and lab hiding have stripped bound D-pad and Frame Advance bits,
    // so unbound/remapped D-pad directions and Nunchuk 1/2 are covered alongside
    // face/shoulder buttons, sticks (>= 24), and per-controller analog triggers
    // (GCC >= 45, Classic >= 57).
    inline bool padHasLiveInput(u32 controllerType, u32 held, s8 sx, s8 sy, s8 cx, s8 cy, u8 lAnalog, u8 rAnalog)
    {
        enum { kLiveStick = 24 };
        u32 mask = kPadA | kPadB | kPadX | kPadY | kPadZ | kPadL | kPadR | kPadDLeft | kPadDRight | kPadDDown
                   | kPadDUp;
        if (controllerType == kPadTypeClassic)
        {
            mask |= kPadClassicZL | kPadClassicZR;
        }
        else if (controllerType == kPadTypeWiimote)
        {
            mask |= kPadWiiA;
        }
        else if (controllerType == kPadTypeNunchuk)
        {
            mask |= kPadWii1 | kPadWii2;
        }
        if ((held & mask) != 0u)
        {
            return true;
        }
        int v[4] = {sx, sy, cx, cy};
        for (int i = 0; i < 4; i++)
        {
            if (v[i] >= kLiveStick || v[i] <= -kLiveStick)
            {
                return true;
            }
        }
        return analogTriggerHeld(controllerType, lAnalog) || analogTriggerHeld(controllerType, rAnalog);
    }

    const InMatchPad& inMatchPad(u32 controllerType);
    const char* pauseHint(u32 controllerType);
    // isDecrement == false: main::AdvanceButton; true: main::RewindButton.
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

    // Per-controller quick-exit chord (L+R+A+Start on GCC/Classic, C+Z+A++ on Nunchuk,
    // B+1+2++ on Sideways Wiimote).
    inline bool quickExitChordHeld(u32 controllerType, u32 held)
    {
        if (controllerType == kPadTypeNunchuk)
        {
            const u32 mask = kPadNunchukC | kPadZ | kPadA | kPadStart;
            return (held & mask) == mask;
        }
        if (controllerType == kPadTypeWiimote)
        {
            const u32 mask = kPadWiiB | kPadWii1 | kPadWii2 | kPadStart;
            return (held & mask) == mask;
        }
        const u32 base = kPadL | kPadR | kPadA;
        u32 startBits = inMatchPad(controllerType).start;
        return (held & base) == base && (held & startBits) != 0u;
    }

    // Rising edge of quickExitChordHeld: true only on the frame the chord completes.
    inline bool quickExitChordTriggered(u32 controllerType, u32 held, u32 pressed)
    {
        return pressed != 0u && quickExitChordHeld(controllerType, held)
               && !quickExitChordHeld(controllerType, held & ~pressed);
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
