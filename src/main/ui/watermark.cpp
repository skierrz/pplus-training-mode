#include "main/ui/watermark.h"

#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/ui/hud_layout.h"
#include "main/ui/style.h"
#include "shared/version.h"

namespace tm {
namespace ui {
    static const char kText[] = TM_VERSION_MARK;

    void drawWatermark()
    {
        // Whisper-quiet ~40% watermark inside y <= 456.0 (5% CRT safe) preserving
        // clip/bug-report traceability with zero 60 fps glare.
        float scale = style::scaleForCap(style::kTypeMicro);
        float x = layout::kWatermarkRight - style::w(style::kFibHair) - style::boldWidth(kText, scale);
        gfx::textShadow(x, style::textYForCap(layout::kWatermarkCapTop - 1.0f, scale), kText, 0xD8D8D868u,
                        0x00000058u, scale, scale, gfx::xScale(), 1.0f);
    }

    void drawOnboardHint(u16 frame)
    {
        if (frame >= 660u)
        {
            return;
        }
        float alpha = frame < 12u ? style::i2f(frame + 1) * (1.0f / 12.0f)
                                  : (frame >= 630u ? style::i2f(660 - frame) * (1.0f / 30.0f) : 1.0f);
        static const char kHint[] = "Start: Lab Menu  -  D-Right/Left: Save/Load";
        // Top-left inside 5% CRT safe margin: full dark outline matches live sky hints
        // so bright Battlefield clouds stay crisp at 640x480 CRT.
        float scale = style::scaleForCap(style::kTypeMicro);
        gfx::textOutlined(layout::kSafeMarginX, style::textYForCap(layout::kSafeMarginY + 2.0f, scale), kHint,
                          style::scaleAlpha(0xEEF4F8E6u, alpha), style::scaleAlpha(0x000000D4u, alpha), scale, scale,
                          gfx::xScale(), 1.0f);
    }
}
}
