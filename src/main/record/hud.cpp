#include "main/record/hud.h"

#include <cstdio>

#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/record/slots.h"
#include "main/ui/hud_layout.h"
#include "main/ui/style.h"

namespace tm {
namespace record {
    using namespace ui::style;

    // Bottom-centre seekbar geometry in 640x480 2D space inside the 5% safe area.
    static const float kBarCentreY = ui::layout::kRecBarCentreY;
    static const float kBarW = 280.0f;
    static const float kBarH = ui::layout::kRecBarHeight;
    static const float kTrackLeft = 232.0f;
    static const float kTrackW = 176.0f;
    static const float kTrackH = 4.0f;
    static const float kKnobW = 3.0f;
    static const float kKnobH = 12.0f;
    static const float kLeftNumberX = 204.0f;
    static const float kRightNumberX = 436.0f;
    static const float kNumberCap = 10.5f;
    static const float kNumberMaxW = 42.0f;

    // Sleek smoked dark-slate seekbar palette (lifted future-track contrast over busy stages).
    static const gfx::Rgba kBar = 0x090E16DC;
    static const gfx::Rgba kTrack = 0x526680EC;
    static const gfx::Rgba kRecFill = 0xEE3E48FF;
    static const gfx::Rgba kRecDot = 0xF43B46FF;
    static const gfx::Rgba kRecDotRing = 0x05080DE4;
    static const gfx::Rgba kPlayFill = 0x44C4F8DC;
    static const gfx::Rgba kKnob = 0xF4F8FCFF;
    static const gfx::Rgba kShadow = 0x000000D4;
    static const gfx::Rgba kWhite = 0xF1F5F9FF;
    static const gfx::Rgba kWarn = 0xFACC15FF; // >= 80% capacity
    static const gfx::Rgba kFull = 0xFF948AFF; // full
    static const gfx::Rgba kMessageBox = 0x0B1018D8;

    enum { kSlotMessage = gfx::kTextSlots - 4 };

    static void number(float centre, const char* text, gfx::Rgba color)
    {
        float scale = scaleForCap(kNumberCap);
        float width = boldWidth(text, scale);
        float room = w(kNumberMaxW);
        float sx = scale;
        if (width > room && width > 0.0f)
        {
            sx = scale * room / width;
            width = room;
        }
        float x = cx(centre) - width * 0.5f;
        float y = textYForCap(kBarCentreY - kNumberCap * 0.5f, scale);
        boldText(x + gfx::xScale(), y + 1.0f, text, kShadow, sx, scale);
        boldText(x, y, text, color, sx, scale);
    }

    void hudDraw(const HudInfo& info)
    {
        if (info.message != NULL)
        {
            gfx::textBox(kSlotMessage, 320.0f, ui::layout::kRecMessageY, info.message, kFull, kMessageBox, 0.55f, true);
        }
        if (info.mode == kHudHidden)
        {
            return;
        }
        float top = kBarCentreY - kBarH * 0.5f;
        float trackY = kBarCentreY - kTrackH * 0.5f;
        // Keep rect(0) = outer bar and rect(1) = full track for host text_fit bounds checks.
        gfx::fillRect(cx(320.0f - kBarW * 0.5f), top, w(kBarW), kBarH, kBar);
        gfx::fillRect(cx(kTrackLeft), trackY, w(kTrackW), kTrackH, kTrack);
        char left[8];
        char right[8];
        if (info.mode == kHudRecord || info.mode == kHudArmed || info.mode == kHudControl)
        {
            int frame = info.frame < kMaxFrames ? info.frame : kMaxFrames;
            if (frame < 0)
            {
                frame = 0;
            }
            gfx::Rgba capColor = frame >= kMaxFrames ? kFull : (frame * 5 >= kMaxFrames * 4 ? kWarn : kRecFill);
            if (info.mode == kHudRecord && frame > 0)
            {
                float frac = static_cast<float>(frame) / static_cast<float>(kMaxFrames);
                float fillW = frac * kTrackW;
                if (fillW < 2.0f)
                {
                    fillW = 2.0f;
                }
                gfx::fillRect(cx(kTrackLeft), trackY, w(fillW), kTrackH, capColor);
                float tipX = kTrackLeft + fillW - 1.5f;
                if (tipX < kTrackLeft)
                {
                    tipX = kTrackLeft;
                }
                gfx::fillRect(cx(tipX), kBarCentreY - 4.5f, w(2.0f), 9.0f, kKnob);
            }
            else if (info.mode == kHudArmed)
            {
                gfx::fillRect(cx(kTrackLeft), kBarCentreY - 4.5f, w(2.5f), 9.0f, kWarn);
            }
            gfx::Rgba color = frame >= kMaxFrames ? kFull : (frame * 5 >= kMaxFrames * 4 ? kWarn : kWhite);
            snprintf(left, sizeof(left), "%d", frame);
            if (info.mode == kHudRecord)
            {
                // Unmistakable left-side red dot + REC cue; live frame counter on right.
                float recCap = 9.5f;
                float recScale = scaleForCap(recCap);
                float recW = boldWidth("REC", recScale);
                float dotR = 3.2f;
                float dotSpan = w(dotR * 2.0f + 4.0f);
                float totalW = dotSpan + recW;
                float clusterX = cx(206.0f) - totalW * 0.5f;
                float dotCx = clusterX + w(dotR);
                gfx::fillEllipse(dotCx, kBarCentreY, w(dotR + 1.0f), dotR + 1.0f, kRecDotRing);
                gfx::fillEllipse(dotCx, kBarCentreY, w(dotR), dotR, kRecDot);
                float recX = clusterX + dotSpan;
                float recY = textYForCap(kBarCentreY - recCap * 0.5f, recScale);
                boldText(recX + gfx::xScale(), recY + 1.0f, "REC", kShadow, recScale, recScale);
                boldText(recX, recY, "REC", kFull, recScale, recScale);
                number(kRightNumberX, left, color);
            }
            else
            {
                number(kLeftNumberX, left, kWhite);
                const char* tag = info.mode == kHudArmed ? "Armed" : "Ctrl";
                gfx::Rgba tagColor = info.mode == kHudArmed ? kWarn : kWhite;
                number(kRightNumberX, tag, tagColor);
            }
        }
        else
        {
            int frame = info.frame;
            int end = info.end;
            if (frame >= end)
            {
                end = frame;
            }
            if (!info.random)
            {
                float at = end > 0 ? static_cast<float>(frame) / static_cast<float>(end) : 0.0f;
                if (at > 0.0f)
                {
                    gfx::fillRect(cx(kTrackLeft), trackY, w(at * kTrackW), kTrackH, kPlayFill);
                }
                float knob = kTrackLeft + at * kTrackW - kKnobW * 0.5f;
                gfx::fillRect(cx(knob), kBarCentreY - kKnobH * 0.5f, w(kKnobW), kKnobH, kKnob);
            }
            snprintf(left, sizeof(left), "%d", frame);
            number(kLeftNumberX, left, kWhite);
            if (info.random)
            {
                number(kRightNumberX, "?", kWhite);
            }
            else
            {
                snprintf(right, sizeof(right), "%d", end);
                number(kRightNumberX, right, kWhite);
            }
        }
    }
}
}
