#pragma once

#include <string.h>
#include <types.h>

#include "main/gfx/draw.h"
#include "main/ui/osd_place.h"

// Per-player on-screen display (OSD) message stacks. Each message lives
// kLifetime game frames with a shrinking progress strip, glides into place,
// and fades away on expiry; a new message with the same id replaces the old
// one in that player's stack. Static storage only.
namespace tm {
namespace osd {
    enum {
        kPlayers = 4,
        kPerPlayer = 6,
        kMaxLines = 3,
        kLineChars = 32,
        kLifetime = 240, // game frames (4.0 s calm persistence)
        kAnimFrames = 5
    };

    // Message ids; posting with an existing id replaces that message in place.
    enum Id {
        kIdWavedash = 0,
        kIdLCancel,
        kIdActOos,
        kIdDashback,
        kIdPowershield,
        kIdSdi,
        kIdLockout,
        kIdItemThrow,
        kIdBoostGrab,
        kIdActOoLag,
        kIdActOoAirborne,
        kIdJumpCancel,
        kIdFastfall,
        kIdFrameAdvantage,
        kIdCombo,
        kIdGrabBreakout,
        kIdCliffwait,
        kIdActOoHitstun,
        kIdFrameAdvantageHit,
        kIdGalint,
        kIdSavestate,
        kIdPPlusTech,
        kIdRar,
        kIdBReverse,
        kIdAutoFade
    };

    // Bold arcade P+ status colours: neutral, positive, negative, caution.
    static const gfx::Rgba kWhite = 0xF1F5F9FF;
    static const gfx::Rgba kGreen = 0x2CE872FF;
    static const gfx::Rgba kRed = 0xFF4250FF;
    static const gfx::Rgba kYellow = 0xFFD426FF;

    // Sign-based frame advantage colour: positive green, zero neutral, negative red.
    inline gfx::Rgba frameAdvantageColor(int value)
    {
        return value > 0 ? kGreen : (value < 0 ? kRed : kWhite);
    }

    // Wavedash angle bands derived from P+'s shallowest downward airdodge
    // (stick (96, -28) -> 16.26 deg after P+'s radius-100 cap, 0.010325 scale,
    // and 0.28 dead zone at 0x8056EDB8 / 0x800481A0): 16.2..22.0 deg green
    // (long), 22.0..30.0 deg yellow (mid), else neutral white.
    inline gfx::Rgba wavedashAngleColor(float angle)
    {
        if (angle < 16.2f || angle > 30.0f)
        {
            return kWhite;
        }
        return angle < 22.0f ? kGreen : kYellow;
    }

    // Rolling OSD stacking coalesces same-id updates that belong to one rep:
    // live kIdCombo, same-hitlag multi-hit kIdSdi (<= 20f), same-ledgedash
    // Hang -> GALINT (kIdGalint <= 90f), and Shield Adv "Actual:" corrections.
    inline bool rollingShouldCoalesce(int id, s32 ageFrames, const char* existingLine1, const char* incomingBuf)
    {
        if (id == kIdCombo)
        {
            return true;
        }
        if (id == kIdSdi)
        {
            return ageFrames <= 20;
        }
        if (id == kIdGalint)
        {
            return existingLine1 != NULL && ageFrames <= 90
                   && existingLine1[0] == 'H' && existingLine1[1] == 'a' && existingLine1[2] == 'n'
                   && existingLine1[3] == 'g' && existingLine1[4] == ' ';
        }
        if (id == kIdFrameAdvantage)
        {
            if (incomingBuf == NULL || ageFrames > 180)
            {
                return false;
            }
            for (const char* p = incomingBuf; *p != '\0'; p++)
            {
                if (*p == '\n')
                {
                    return p[1] == 'A' && p[2] == 'c' && p[3] == 't' && p[4] == 'u' && p[5] == 'a'
                           && p[6] == 'l' && p[7] == ':';
                }
            }
            return false;
        }
        return false;
    }

    struct Message;

    void attach();
    void detach();
    void reset();

    // An osd::Position (osd_place.h); any other value falls back to HUD.
    void setPosition(int position);

    // Suppresses normal Individual OSD posts during Auto-Fade Blind Flow while
    // keeping kIdAutoFade transition toasts visible.
    void setAutoFadeSuppress(bool suppress);

    // Posts a message for `player` (HUD slot 0-3), human or CPU. Splits text
    // on '\n' (at most kMaxLines of kLineChars), each line starting in `color`.
    Message* post(int player, int id, gfx::Rgba color, const char* format, ...);
    void lineColor(Message* message, int line, gfx::Rgba color);

    // True if any active message will be drawn on this frame.
    bool visible();
    // Inside a gfx::begin()/end() pass.
    void draw();

    // Returns 0.32f when Display > Theme > Fade Over Fighters is On and any live
    // fighter's projected screen center overlaps [x0..x1, y0..y1], else 1.0f.
    float fighterOcclusionAlpha(float x0, float y0, float x1, float y1);
}
}
