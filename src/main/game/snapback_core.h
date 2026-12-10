#pragma once

#include <types.h>

// Pure host-testable GameCube analog stick snapback filter (opt-in, default Off).
// Suppresses 1-2 frame opposite-side overshoot bounces (|v| <= 54) right after
// rapid release from high deflection (|v| >= 56) while letting intentional
// full-rim opposite dashbacks (|v| >= 56) pass through with zero frames of lag.
namespace tm {
namespace game {
    struct SnapbackAxis {
        s8 prevVal;
        s8 peakDir;     // -1, 0, +1
        u8 armedFrames; // countdown after leaving >= kSnapbackPeakThresh
        u8 clampFrames; // consecutive opposite-side bounce frames clamped
    };

    struct SnapbackPort {
        SnapbackAxis x;
        SnapbackAxis y;
    };

    enum {
        kSnapbackPeakThresh = 56,   // >= ~0.70 full-rim deflection arms release guard
        kSnapbackBounceMax = 54,    // opposite overshoot <= 54 is clamped; >= 55 passes with 0f lag
        kSnapbackDeadzone = 15,     // neutral resting zone
        kSnapbackArmWindow = 3,     // frames after peak release during which bounce may arrive
        kSnapbackMaxClampFrames = 2 // cap suppression to 2f so intentional opposite tilt never stalls
    };

    static inline s8 snapbackStepAxis(SnapbackAxis& st, s8 raw)
    {
        int v = static_cast<int>(raw);
        int av = v < 0 ? -v : v;
        s8 dir = v > 0 ? static_cast<s8>(1) : (v < 0 ? static_cast<s8>(-1) : static_cast<s8>(0));
        s8 out = raw;
        if (av >= kSnapbackPeakThresh)
        {
            st.peakDir = dir;
            st.armedFrames = kSnapbackArmWindow;
            st.clampFrames = 0;
        }
        else if (st.armedFrames > 0 && st.peakDir != 0)
        {
            bool bounce = (dir == -st.peakDir && av > kSnapbackDeadzone && av <= kSnapbackBounceMax);
            if (bounce && st.clampFrames < kSnapbackMaxClampFrames)
            {
                st.clampFrames++;
                out = 0;
            }
            else if (bounce || (av <= kSnapbackDeadzone && st.clampFrames > 0) || --st.armedFrames == 0)
            {
                st.peakDir = 0;
                st.armedFrames = 0;
                st.clampFrames = 0;
            }
            else if (av > kSnapbackDeadzone)
            {
                st.clampFrames = 0;
            }
        }
        else
        {
            st.peakDir = 0;
            st.armedFrames = 0;
            st.clampFrames = 0;
        }
        st.prevVal = out;
        return out;
    }

    static inline void snapbackStepPort(SnapbackPort& port, s8& stickX, s8& stickY)
    {
        stickX = snapbackStepAxis(port.x, stickX);
        stickY = snapbackStepAxis(port.y, stickY);
    }
}
}
