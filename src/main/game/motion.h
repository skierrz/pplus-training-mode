#pragma once

#include <types.h>

class Fighter;

namespace tm {
namespace game {
    // The fighter's current animation (subaction): its kind, frame and
    // length, and its name from the animation file the game loaded.
    struct MotionInfo {
        int kind;
        int frame;
        float exactFrame; // the frame as the game keeps it (fractional when the rate is not 1)
        int length;
        const char* name; // NULL if not readable
    };

    // NW4R CHR0 m_animLength stores actual_frames + 1 (terminal keyframe endpoint;
    // soAnimChr::isEnd ends/wraps when frame >= m_animLength - 1).
    static inline int motionFrameCount(const MotionInfo& mi)
    {
        return mi.length > 1 ? (mi.length - 1) : mi.length;
    }

    // 1-indexed community frame number matching motionFrameCount(mi):
    // raw 0..actual-1 maps to 1..actual (clamped when a non-looping clip holds on end).
    static inline int motionDisplayFrame(const MotionInfo& mi)
    {
        int total = motionFrameCount(mi);
        int f = mi.frame + 1;
        if (f < 1)
        {
            return 1;
        }
        if (total > 0 && f > total)
        {
            return total;
        }
        return f;
    }

    bool readMotion(Fighter* fighter, MotionInfo& out);
}
}
