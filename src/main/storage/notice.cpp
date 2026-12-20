#include "main/storage/notice.h"

#include <cstdarg>
#include <cstdio>

#include "main/gfx/text.h"
#include "main/ui/hud_layout.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/log.h"

namespace tm {
namespace storage {
    enum {
        kFrames = 105,
        kFadeFrames = 15,
        kSlot = gfx::kTextSlots - 6
    };
    static const gfx::Rgba kBox = 0x101010B8;
    static const gfx::Rgba kMenuBox = 0x0B111BF0;
    static const gfx::Rgba kMenuBorder = 0x05080EFF;
    static const gfx::Rgba kTextShadow = 0x000000D8;

    static char s_text[64];
    static gfx::Rgba s_color = kNoticeOk;
    static int s_timer = 0;

    void notice(gfx::Rgba color, const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        vsnprintf(s_text, sizeof(s_text), format, args);
        va_end(args);
        s_color = color;
        s_timer = kFrames;
        TM_LOG("storage: notice: %s\n", s_text);
    }

    void noticeClear()
    {
        s_timer = 0;
    }

    bool noticeActive()
    {
        return s_timer > 0;
    }

    void noticeDraw(bool menuOpen)
    {
        if (s_timer <= 0)
        {
            return;
        }
        s_timer--;
        const float scale = ui::style::scaleForCap(ui::style::kTypeMicro);
        float lineH = gfx::lineHeight(scale);
        if (lineH > 0.0f)
        {
            float y = menuOpen ? ui::layout::menuNoticeY(ui::style::kLabBottom, lineH) : ui::layout::kNoticeY;
            float cx = 320.0f;
            float alpha = s_timer < kFadeFrames ? static_cast<float>(s_timer + 1) / static_cast<float>(kFadeFrames + 1)
                                                : 1.0f;
            const gfx::Rgba col = ui::remapGradeColor(s_color, ui::activeColorblindMode());
            if (menuOpen)
            {
                float xs = gfx::xScale();
                float tw = gfx::textWidth(s_text, scale);
                float padX = 8.0f * xs;
                float padY = 2.5f;
                float bw = tw + padX * 2.0f;
                float bh = lineH + padY * 2.0f;
                float halfBox = bw * 0.5f;
                // Keep long menu-strip notices clear of the bottom-right watermark slot on 4:3
                // (including 19-char nightly marks such as "P+TM n-0000-0000000").
                const float kMaxRight = 468.0f;
                if (cx + halfBox > kMaxRight)
                {
                    cx = kMaxRight - halfBox;
                    float minCx = ui::layout::kSafeMarginX + halfBox;
                    if (cx < minCx)
                    {
                        cx = minCx;
                    }
                }
                float bx = ui::style::snapPx(cx - halfBox);
                float by = ui::style::snapPx(y - padY);
                float ob = 2.0f;
                gfx::fillRect(bx - ob * xs, by - ob, bw + 2.0f * ob * xs, bh + 2.0f * ob,
                              ui::style::scaleAlpha(kMenuBorder, alpha));
                gfx::fillRect(bx, by, bw, bh, ui::style::scaleAlpha(kMenuBox, alpha));
                gfx::textShadow(bx + padX, by + padY, s_text, ui::style::scaleAlpha(col, alpha),
                                ui::style::scaleAlpha(kTextShadow, alpha), scale, scale, xs, 1.0f);
                return;
            }
            gfx::textBox(kSlot, cx, y, s_text, ui::style::scaleAlpha(col, alpha),
                         ui::style::scaleAlpha(kBox, alpha), scale, true);
        }
    }
}
}
