#include "main/ui/watermark.h"

#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/hud_layout.h"
#include "main/ui/style.h"
#include "shared/version.h"

namespace tm {
namespace ui {
    static const char kText[] = TM_VERSION_MARK;
    static const gfx::Rgba kShadow = 0x000000D4;

    void drawWatermark()
    {
        // Keep at kTypeMicro (8.0 px CRT cap floor) inside y <= 456.0 (5% CRT safe)
        // with a crisp 1px drop shadow (replaces chunky 5-pass outline).
        const float cap = style::kTypeMicro;
        const float capTop = layout::kWatermarkCapTop - 1.0f;
        float scale = style::scaleForCap(cap);
        float width = style::boldWidth(kText, scale);
        float padX = style::w(style::kFibHair);
        float xs = gfx::xScale();
        float x = layout::kWatermarkRight - padX - width;
        float y = style::textYForCap(capTop, scale);
        style::boldText(x + xs, y + 1.0f, kText, kShadow, scale, scale);
        style::boldText(x, y, kText, 0xEEF4F8DC, scale, scale);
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
            alpha = static_cast<float>(frame + 1u) / 12.0f;
        }
        else if (frame >= 630u)
        {
            alpha = static_cast<float>(660u - frame) / 30.0f;
        }
        static const char kHint[] = "Start: Lab Menu  |  D-Right/Left: Save/Load";
        const float cap = style::kTypeMicro;
        const float capTop = layout::kWatermarkCapTop - 1.0f;
        float scale = style::scaleForCap(cap);
        float xs = gfx::xScale();
        float x = layout::kSafeMarginX;
        float y = style::textYForCap(capTop, scale);
        gfx::text(x + xs, y + 1.0f, kHint, style::scaleAlpha(kShadow, alpha), scale, scale);
        gfx::text(x, y, kHint, style::scaleAlpha(0xEEF4F8D0u, alpha), scale, scale);
    }
}
}
