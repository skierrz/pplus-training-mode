#pragma once

#include <types.h>

#include "main/gfx/draw.h"
#include "main/settings.h"

// Pure monochrome OSD style (Bare Text / Smoked ~55% / Solid ~88%) and
// drop-shadow helpers shared by osd.cpp and host tests.
namespace tm {
namespace osd {
    enum {
        kNeutralBgRgb = 0x101010u,
        kShadowAlphaStepMax = main::kOsdStyleSolid
    };

    struct ThemeColors {
        gfx::Rgba bodyColor;
        gfx::Rgba trackColor;
        gfx::Rgba shadowColor;
    };

    static inline u8 clampBgStyle(u8 raw)
    {
        return raw > main::kOsdStyleSolid ? static_cast<u8>(main::kOsdStyleSmoked) : raw;
    }

    static inline u8 bodyAlphaByte(u8 style)
    {
        u8 s = clampBgStyle(style);
        if (s == main::kOsdStyleBare) return 0x00u;
        if (s == main::kOsdStyleSolid) return 0xE0u; // ~88%
        return 0x8Cu;                                 // ~55% smoked neutral
    }

    static inline u8 trackAlphaByte(u8 style)
    {
        u8 body = bodyAlphaByte(style);
        return body == 0 ? 0 : static_cast<u8>(body + ((255u - body) >> 4));
    }

    static inline gfx::Rgba dropShadowColor(u8 style)
    {
        u8 s = clampBgStyle(style);
        if (s == main::kOsdStyleBare) return 0x000000D8u;
        if (s == main::kOsdStyleSolid) return 0x00000040u;
        return 0x00000090u;
    }

    static inline void resolveThemeTo(u8 /*bgColor*/, u8 bgStyle, ThemeColors& out)
    {
        u8 a = bodyAlphaByte(bgStyle);
        gfx::Rgba body = 0;
        gfx::Rgba track = 0;
        if (a != 0)
        {
            body = (static_cast<gfx::Rgba>(kNeutralBgRgb) << 8) | a;
            track = 0x08080800u | static_cast<gfx::Rgba>(a + ((255u - a) >> 4));
        }
        out.bodyColor = body;
        out.trackColor = track;
        out.shadowColor = dropShadowColor(bgStyle);
    }

    static inline ThemeColors resolveTheme(u8 bgColor, u8 bgStyle)
    {
        ThemeColors out;
        resolveThemeTo(bgColor, bgStyle, out);
        return out;
    }
}
}
