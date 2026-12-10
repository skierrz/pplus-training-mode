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
    static const float kBarLeft = 180.0f;
    static const float kBarW = 280.0f;
    static const float kBarH = ui::layout::kRecBarHeight;
    static const float kTrackLeft = 232.0f;
    static const float kTrackW = 176.0f;
    static const float kTrackH = 4.0f;
    static const float kKnobW = 3.0f;
    static const float kKnobH = 12.0f;
    static const float kLeftNumberX = 206.0f;
    static const float kRightNumberX = 434.0f;
    static const float kNumberCap = 10.5f;
    static const float kNumberMaxW = 44.0f;

    // Frameless monochrome thin seekbar rail (pure charcoal chrome over live 60 fps play).
    static const gfx::Rgba kBar = 0x08080874;
    static const gfx::Rgba kTrack = 0x525252DC;
    static const gfx::Rgba kRecFill = 0xEE3E48FF;
    static const gfx::Rgba kRecDot = 0xF43B46FF;
    static const gfx::Rgba kRecDotRing = 0x080808E4;
    static const gfx::Rgba kPlayFill = 0x44C4F8DC;
    static const gfx::Rgba kCancelFill = 0x7AC4D8A8; // 66% muted cool silver-cyan fill when cancelled live
    static const gfx::Rgba kCancelTick = 0xD8E4ECB8; // subtle dimmed tick at live cancel point
    static const gfx::Rgba kDriveBlue = 0x2E90FFFF;  // P2 blue for DRIVE CPU
    static const gfx::Rgba kKnob = 0xF4F4F4FF;
    static const gfx::Rgba kShadow = 0x000000D4;
    static const gfx::Rgba kWhite = 0xF4F4F4FF;
    static const gfx::Rgba kMuted = 0xB8B8B8D8;
    static const gfx::Rgba kWarn = 0xFFD426FF; // Gold: Wait Input / Armed / Live / >=80% capacity
    static const gfx::Rgba kFull = 0xFF4250FF; // Red: REC / Re-Record tip / 100% capacity
    static const gfx::Rgba kMessageBox = 0x101010C8;

    enum { kSlotMessage = gfx::kTextSlots - 4 };

    static void drawZoneText(float zoneLeft, float zoneRight, const char* text, gfx::Rgba color, float cap)
    {
        float scale = scaleForCap(cap);
        float width = boldWidth(text, scale);
        float pad = 3.0f;
        float room = w((zoneRight - zoneLeft) - pad * 2.0f);
        if (room < 4.0f)
        {
            room = 4.0f;
        }
        float sx = scale;
        if (width > room && width > 0.0f)
        {
            sx = scale * room / width;
            width = room;
        }
        float centre = (zoneLeft + zoneRight) * 0.5f;
        float x = cx(centre) - width * 0.5f;
        float y = textYForCap(kBarCentreY - cap * 0.5f, scale);
        gfx::textShadow(x, y, text, color, kShadow, sx, scale, gfx::xScale(), 1.0f);
    }

    static void drawDotLabel(float zoneLeft, float zoneRight, const char* text, gfx::Rgba textColor,
                             gfx::Rgba dotColor, bool hollow, float cap)
    {
        float scale = scaleForCap(cap);
        float dotR = 3.0f;
        float dotGap = 4.0f;
        float dotSpan = gw(dotR * 2.0f + dotGap);
        float pad = 4.0f;
        float room = w((zoneRight - zoneLeft) - pad * 2.0f) - dotSpan;
        if (room < 4.0f)
        {
            room = 4.0f;
        }
        float width = boldWidth(text, scale);
        float sx = scale;
        if (width > room && width > 0.0f)
        {
            sx = scale * room / width;
            width = room;
        }
        float totalW = dotSpan + width;
        float centre = (zoneLeft + zoneRight) * 0.5f;
        float clusterX = cx(centre) - totalW * 0.5f;
        float dotCx = clusterX + gw(dotR);
        gfx::fillEllipse(dotCx, kBarCentreY, gw(dotR + 1.0f), dotR + 1.0f, kRecDotRing);
        gfx::fillEllipse(dotCx, kBarCentreY, gw(dotR), dotR, dotColor);
        if (hollow)
        {
            gfx::fillEllipse(dotCx, kBarCentreY, gw(dotR - 1.4f), dotR - 1.4f, kRecDotRing);
        }
        float tx = clusterX + dotSpan;
        float ty = textYForCap(kBarCentreY - cap * 0.5f, scale);
        gfx::textShadow(tx, ty, text, textColor, kShadow, sx, scale, gfx::xScale(), 1.0f);
    }

    static void formatRecLabel(char* out, int cap, const char* prefix, u8 sideMask, u8 slotNum)
    {
        if (sideMask == 3u)
        {
            snprintf(out, cap, "%s BOTH", prefix);
        }
        else if (sideMask == 1u)
        {
            if (slotNum >= 1u && slotNum <= 12u)
            {
                snprintf(out, cap, "%s P1 S%u", prefix, static_cast<unsigned>(slotNum));
            }
            else
            {
                snprintf(out, cap, "%s P1", prefix);
            }
        }
        else if (sideMask == 2u)
        {
            if (slotNum >= 1u && slotNum <= 12u)
            {
                snprintf(out, cap, "%s CPU S%u", prefix, static_cast<unsigned>(slotNum));
            }
            else
            {
                snprintf(out, cap, "%s CPU", prefix);
            }
        }
        else
        {
            snprintf(out, cap, "%s", prefix);
        }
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
        float barRight = kBarLeft + kBarW;

        char left[20];
        char right[12];
        if (info.mode == kHudControl)
        {
            // Compact centered pill sized to DRIVE CPU (no timeline, no inert track).
            static const float kCtrlW = 96.0f;
            float ctrlL = 320.0f - kCtrlW * 0.5f;
            gfx::fillRect(cx(ctrlL), top, w(kCtrlW), kBarH, kBar);
            drawZoneText(ctrlL, ctrlL + kCtrlW, "DRIVE CPU", kDriveBlue, 9.5f);
            return;
        }

        // Keep rect(0) = outer bar and rect(1) = track for host text_fit bounds checks.
        gfx::fillRect(cx(kBarLeft), top, w(kBarW), kBarH, kBar);

        if (info.mode == kHudWaitInput)
        {
            // WAIT INPUT (gold) + gold left edge bar; preserve end/? on right if playing.
            float trL = 276.0f;
            bool hasRight = info.random || info.end > 0;
            float trW = hasRight ? 132.0f : 174.0f;
            gfx::fillRect(cx(trL), trackY, w(trW), kTrackH, kTrack);
            gfx::fillRect(cx(trL), kBarCentreY - kKnobH * 0.5f, gw(3.0f), kKnobH, kWarn);
            drawZoneText(kBarLeft, trL, "WAIT INPUT", kWarn, 9.2f);
            if (info.random)
            {
                drawZoneText(trL + trW, barRight, "?", kWhite, kNumberCap);
            }
            else if (info.end > 0)
            {
                snprintf(right, sizeof(right), "%d", info.end);
                drawZoneText(trL + trW, barRight, right, kWhite, kNumberCap);
            }
            return;
        }

        if (info.mode == kHudArmed)
        {
            // Hollow gold dot + ARMED CPU S1 (or P1 S1) | gold start tick | Input.
            float trL = 294.0f;
            float trW = 114.0f;
            gfx::fillRect(cx(trL), trackY, w(trW), kTrackH, kTrack);
            gfx::fillRect(cx(trL), kBarCentreY - 4.5f, gw(2.5f), 9.0f, kWarn);
            formatRecLabel(left, sizeof(left), "ARMED", info.sideMask, info.slotNum);
            drawDotLabel(kBarLeft, trL, left, kWarn, kWarn, true, 8.8f);
            drawZoneText(trL + trW, barRight, "Ready", kWarn, 9.5f);
            return;
        }

        if (info.mode == kHudRecord)
        {
            // Solid red dot + REC CPU S1 (or P1 S1) | red fill (gold >=80%, red 100%) | frame.
            float trL = 278.0f;
            float trW = 132.0f;
            gfx::fillRect(cx(trL), trackY, w(trW), kTrackH, kTrack);
            int frame = info.frame < kMaxFrames ? info.frame : kMaxFrames;
            if (frame < 0)
            {
                frame = 0;
            }
            gfx::Rgba capColor = frame >= kMaxFrames ? kFull : (frame * 5 >= kMaxFrames * 4 ? kWarn : kRecFill);
            if (frame > 0)
            {
                float frac = static_cast<float>(frame) / static_cast<float>(kMaxFrames);
                float fillW = frac * trW;
                if (fillW < 2.0f)
                {
                    fillW = 2.0f;
                }
                gfx::fillRect(cx(trL), trackY, w(fillW), kTrackH, capColor);
                float tipW = gw(2.0f);
                float tipX = cx(trL + fillW) - tipW * 0.5f;
                float minTipX = cx(trL);
                if (tipX < minTipX)
                {
                    tipX = minTipX;
                }
                gfx::fillRect(tipX, kBarCentreY - 4.5f, tipW, 9.0f, kKnob);
            }
            gfx::Rgba numCol = frame >= kMaxFrames ? kFull : (frame * 5 >= kMaxFrames * 4 ? kWarn : kWhite);
            formatRecLabel(left, sizeof(left), "REC", info.sideMask, info.slotNum);
            drawDotLabel(kBarLeft, trL, left, kFull, kRecDot, false, 9.0f);
            snprintf(right, sizeof(right), "%d", frame);
            drawZoneText(trL + trW, barRight, right, numCol, kNumberCap);
            return;
        }

        // Playback (known or Random Mix), Re-Record Pre-Punch-In, or Cancelled on Input (LIVE).
        gfx::fillRect(cx(kTrackLeft), trackY, w(kTrackW), kTrackH, kTrack);
        int frame = info.frame < 0 ? 0 : info.frame;
        int end = info.end;
        if (frame >= end)
        {
            end = frame;
        }
        const bool isReRecord = info.mode == kHudReRecordPlay;
        const bool isLive = info.mode == kHudLiveCancelled;
        if (!info.random)
        {
            float at = end > 0 ? static_cast<float>(frame) / static_cast<float>(end) : 0.0f;
            if (at > 0.0f)
            {
                gfx::fillRect(cx(kTrackLeft), trackY, w(at * kTrackW), kTrackH,
                              isLive ? kCancelFill : kPlayFill);
            }
            if (isLive)
            {
                float tickW = gw(2.0f);
                float tickX = cx(kTrackLeft + at * kTrackW) - tickW * 0.5f;
                gfx::fillRect(tickX, kBarCentreY - 4.5f, tickW, 9.0f, kCancelTick);
            }
            else
            {
                float knobW = gw(kKnobW);
                float knobX = cx(kTrackLeft + at * kTrackW) - knobW * 0.5f;
                gfx::fillRect(knobX, kBarCentreY - kKnobH * 0.5f, knobW, kKnobH,
                              isReRecord ? kRecDot : kKnob);
            }
        }
        snprintf(left, sizeof(left), "%d", frame);
        if (isReRecord)
        {
            drawDotLabel(kBarLeft, kTrackLeft, left, kWhite, kRecDot, false, 9.8f);
        }
        else
        {
            drawZoneText(kBarLeft, kTrackLeft, left, isLive ? kMuted : kWhite, kNumberCap);
        }
        if (isLive)
        {
            drawZoneText(kTrackLeft + kTrackW, barRight, "LIVE", kWarn, 9.8f);
        }
        else if (info.random)
        {
            drawZoneText(kTrackLeft + kTrackW, barRight, "?", kWhite, kNumberCap);
        }
        else
        {
            snprintf(right, sizeof(right), "%d", end);
            drawZoneText(kTrackLeft + kTrackW, barRight, right, kWhite, kNumberCap);
        }
    }
}
}
