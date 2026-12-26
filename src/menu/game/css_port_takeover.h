#pragma once

#include <types.h>

namespace tm {
namespace menu {
    struct CssPortInput {
        u32 held;
        u32 pressed;
        u32 type;
        s8 stickX;
        s8 stickY;
        bool connected;
        bool waitRelease;
    };

    static inline bool cssPortNeutral(const CssPortInput& p, int stickDeadZone)
    {
        return p.held == 0u
               && p.stickX <= stickDeadZone && p.stickX >= -stickDeadZone
               && p.stickY <= stickDeadZone && p.stickY >= -stickDeadZone;
    }

    // Picks a replacement port (0..portCount-1) when the current owner port is
    // disconnected or idle, or returns -1 when ownership should stay put.
    // When `allowPressedWhileWait` is true (live CSS), either a fresh button
    // press or a post-neutral stick deflection claims ownership so a drifting
    // idle pad cannot hijack CSS while an intentional button press works
    // immediately. When false (Boot Mode Select), the claiming port must have
    // gone neutral first (waitRelease == false).
    static inline int pickCssTakeoverPort(int currentOwner, const CssPortInput* ports, int portCount, int stickDeadZone,
                                          bool allowPressedWhileWait = true)
    {
        if (ports == NULL || portCount <= 0)
        {
            return -1;
        }
        if (currentOwner >= 0 && currentOwner < portCount
            && ports[currentOwner].connected && !cssPortNeutral(ports[currentOwner], stickDeadZone))
        {
            return -1;
        }
        for (int i = 0; i < portCount; i++)
        {
            if (i == currentOwner || !ports[i].connected)
            {
                continue;
            }
            const CssPortInput& p = ports[i];
            if ((!p.waitRelease && !cssPortNeutral(p, stickDeadZone))
                || (allowPressedWhileWait && p.pressed != 0u))
            {
                return i;
            }
        }
        return -1;
    }
}
}
