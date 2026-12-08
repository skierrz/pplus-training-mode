#include "main/ui/watermark.h"

#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/hud_layout.h"
#include "main/ui/style.h"
#include "shared/version.h"

namespace tm {
namespace ui {
    static const char kText[] = TM_VERSION_MARK;
    static const gfx::Rgba kShadow = 0x00000058;

    static void drawFootNote(float x, const char* txt, gfx::Rgba col, gfx::Rgba shadow, bool bold)
    {
        float scale = style::scaleForCap(style::kTypeMicro);
        float xs = gfx::xScale();
        float y = style::textYForCap(layout::kWatermarkCapTop - 1.0f, scale);
        if (bold)
        {
            style::boldText(x + xs, y + 1.0f, txt, shadow, scale, scale);
            style::boldText(x, y, txt, col, scale, scale);
        }
        else
        {
            gfx::text(x + xs, y + 1.0f, txt, shadow, scale, scale);
            gfx::text(x, y, txt, col, scale, scale);
        }
    }

    void drawWatermark()
    {
        // Whisper-quiet ~40% watermark inside y <= 456.0 (5% CRT safe) preserving
        // clip/bug-report traceability with zero 60 fps glare.
        float scale = style::scaleForCap(style::kTypeMicro);
        float x = layout::kWatermarkRight - style::w(style::kFibHair) - style::boldWidth(kText, scale);
        drawFootNote(x, kText, 0xD8D8D868u, kShadow, true);
    }

    void drawOnboardHint(u16 frame)
    {
        if (frame >= 660u)
        {
            return;
        }
        float alpha = 1.0f;
        if (frame < 12u)
        {
            alpha = static_cast<float>(frame + 1u) * (1.0f / 12.0f);
        }
        else if (frame >= 630u)
        {
            alpha = static_cast<float>(660u - frame) * (1.0f / 30.0f);
        }
        static const char kHint[] = "Start: Lab Menu  |  D-Right/Left: Save/Load";
        drawFootNote(layout::kSafeMarginX, kHint, style::scaleAlpha(0xEEF4F8D0u, alpha),
                     style::scaleAlpha(kShadow, alpha), false);
    }
}
}
