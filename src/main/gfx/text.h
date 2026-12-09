#pragma once

#include "main/gfx/draw.h"

// Text in the game's resident system font, drawn inside a gfx::begin()/end() pass.
namespace tm {
namespace gfx {
    // Draws `text` (ASCII) with its top-left corner at x,y. Returns the x
    // just past the last character, or x if the font is not usable yet.
    float text(float x, float y, const char* text, Rgba color, float scale);
    // The same with separate x and y scales (before the widescreen squeeze).
    float text(float x, float y, const char* text, Rgba color, float scaleX, float scaleY);
    // Draws 4-way outlined text (offsets +/-ox, +/-oy in outlineColor then fill
    // in color), squeezing X when width exceeds maxW (> 0). Pixel-identical to
    // textWidth() + 5x text() with a single glyph/sheet scan on Wii.
    float textOutlinedFit(float x, float y, float maxW, const char* text, Rgba color, Rgba outlineColor, float scale,
                          float ox, float oy);
    float textOutlined(float x, float y, const char* text, Rgba color, Rgba outlineColor, float scaleX, float scaleY,
                       float ox, float oy);
    // Single-pass drop-shadow text (and fit-to-maxW variant): pixel-identical
    // to shadow text() + foreground text() in one glyph/sheet scan on Wii.
    float textShadow(float x, float y, const char* text, Rgba color, Rgba shadowColor, float scaleX, float scaleY,
                     float shDx, float shDy);
    float textShadowFit(float x, float y, float maxW, const char* text, Rgba color, Rgba shadowColor, float scale,
                        float shDx, float shDy);
    // The width `text` would take at `scale`, measured by printing it
    // transparent off screen; 0 while the font is not usable.
    float textWidth(const char* text, float scale);
    // Tabular fixed-cell numeric text: digits '0'..'9' occupy a uniform cell
    // width (max advance across '0'..'9') centered in-cell so ticking timers
    // and counters never jitter horizontally; '%' renders at 0.8x baseline.
    float textTabularWidth(const char* text, float scale);
    float textTabular(float x, float y, const char* text, Rgba color, float scaleX, float scaleY);
    float textTabular(float x, float y, const char* text, Rgba color, float scale);
    // Single-pass tabular text with drop shadow and horizontal squeeze to maxW (> 0).
    float textTabularShadowFit(float x, float y, float maxW, const char* text, Rgba color, Rgba shadowColor,
                               float scale, float shDx, float shDy);

    // Height of one line of text at `scale`; 0 while the font is not usable.
    float lineHeight(float scale);

    // Brawl's chunky 32x32 resident display font (0x80497DA4 -> 0x81009580).
    // Capitals span 27 units starting 2 units below y (ratio 1.8x vs system
    // font's 15-unit caps). Characters outside its 79-char ASCII CMAP (such as
    // parentheses or angle brackets) automatically fall back to the system font
    // at matching cap height. Falls back cleanly to system font if unloaded.
    bool displayFontLoaded();
    bool displayHasChar(u8 c);
    float displayText(float x, float y, const char* text, Rgba topColor, Rgba botColor, float scaleX, float scaleY,
                      float edgeWidth = 0.0f, Rgba edgeColor = 0);
    float displayText(float x, float y, const char* text, Rgba color, float scale);
    float displayTextWidth(const char* text, float scale);

    // Text on a box that fits it (the box follows the text's width one frame
    // late using slots 0..kTextSlots-1). `centre` true centres the box on x.
    enum { kTextSlots = 48 };
    void textBox(int slot, float x, float y, const char* text, Rgba color, Rgba box, float scale, bool centre);
    // Forget every remembered width (e.g. when a different page is shown).
    void forgetWidths();
    // Optional glyph cache lifecycle (Heaps::Network, fail-closed to CharWriter::Print).
    void textAttach();
    void textDetach();

#ifdef TM_PERF
    void perfTextCalibrate(u32* ticks);
#endif
}
}
