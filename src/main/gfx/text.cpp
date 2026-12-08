#include "main/gfx/text.h"

#include <GX/GXPixel.h>
#include <ms/ms_char_writer.h>
#ifdef __MWERKS__
#include <GX/GXTev.h>
extern "C" void GXSetTevDirect(GXTevStageID);
#endif
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
#include <GX/GXGeometry.h>
#include <GX/GXHardware.h>
#include <GX/GXTexture.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#endif

#include "main/gfx/format_core.h"
#include "shared/perf.h"
#include "shared/pplus_addrs.h"

namespace tm {
namespace gfx {
    // The game's resident system font object (24px) and chunky display font
    // object (32px, slot 2 right beside it in MEM1 MeleeFont). Their word at
    // +0x10 points into the font resource once loaded.
    static void* const kSystemFont = reinterpret_cast<void*>(addrs::dol::kSystemFont);
    static void* const kDisplayFont = reinterpret_cast<void*>(addrs::dol::kDisplayFont);

#if !(defined(TM_MODULE_MAIN) && defined(__MWERKS__))
    static float s_widths[kTextSlots];
#endif

    static bool fontLoaded()
    {
        u32 resource = *reinterpret_cast<const u32*>(reinterpret_cast<u32>(kSystemFont) + 0x10);
        return resource >= 0x80000000 && resource < 0x81800000;
    }

    bool displayFontLoaded()
    {
        u32 resource = *reinterpret_cast<const u32*>(reinterpret_cast<u32>(kDisplayFont) + 0x10);
        return resource >= 0x80000000 && resource < 0x81800000;
    }

    // Verified against live MEM1 RFNU CMAP at 0x81009580: 79 printable ASCII
    // chars present; missing the 16 chars #$()*<>[\]^_`{|}.
    bool displayHasChar(u8 c)
    {
        if (c < 0x20 || c > 0x7E)
        {
            return false;
        }
        static const u32 kMask[3] = {0xAFFFF8E7u, 0x07FFFFFFu, 0x47FFFFFEu};
        u32 idx = static_cast<u32>(c - 0x20);
        return ((kMask[idx >> 5] >> (idx & 31u)) & 1u) != 0u;
    }

    // Constructed on first use, inside the render hook, once the game is up.
    static ms::CharWriter& writer()
    {
        static ms::CharWriter s_writer;
        return s_writer;
    }

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
    // ms::CharWriter::Print (0x8006FE50) queries the font vtable (+0x50) and
    // calls PrintGlyph (0x8007001C), which runs 4 integer divisions (divwu)
    // and a GXBegin(GX_QUADS, 0, 4) per character. Caching the precomputed
    // glyph metrics/UVs per font resource lets us batch runs on the same
    // texture sheet into one GXBegin and compute textWidth() without touching
    // GX at all. Matches 0x8007001C's vertex format, float rounding order,
    // and static texture cache (0x80497EC8).
    enum { kGlyphFirst = 32, kGlyphCodes = 96, kMaxSheets = 16, kBatchChars = 64 };
    struct Glyph {
        u16 u0, v0, u1, v1;
        s8 left;
        u8 width;
        s8 advance;
        u8 height;
        s8 sheetIdx;
        u8 pad;
    };
    struct TexSheet {
        const void* texture;
        GXTexObj obj;
    };
    // Allocated in Heaps::Network on match attach (fail-closed to CharWriter::Print
    // if unavailable) to keep ~1.9 KiB out of the match module's static .bss.
    struct GlyphCache {
        Glyph glyphs[kGlyphCodes];
        TexSheet sheets[kMaxSheets];
        float widths[kTextSlots];
        u8 haveGlyph[kGlyphCodes / 8];
        s8 dispAdvance[kGlyphCodes];
        u8 haveDispAdv[kGlyphCodes / 8];
        u32 sheetCount;
        u32 glyphResource;
        u32 dispResource;
        u32 glyphMinF;
        u32 glyphMagF;
        u8 digitMaxAdv;
    };
    static GlyphCache* s_glyphCache = NULL;

    static float* widthSlots()
    {
        return s_glyphCache != NULL ? s_glyphCache->widths : NULL;
    }

    static void syncGlyphCache(const ms::CharWriter& w)
    {
        GlyphCache* c = s_glyphCache;
        u32 resource = *reinterpret_cast<const u32*>(reinterpret_cast<u32>(kSystemFont) + 0x10);
        u32 minF = static_cast<u32>(w.m_56);
        u32 magF = static_cast<u32>(w.m_60);
        if (resource != c->glyphResource || minF != c->glyphMinF || magF != c->glyphMagF)
        {
            for (u32 i = 0; i < sizeof(c->haveGlyph); i++)
            {
                c->haveGlyph[i] = 0;
            }
            c->sheetCount = 0;
            c->digitMaxAdv = 0;
            c->glyphResource = resource;
            c->glyphMinF = minF;
            c->glyphMagF = magF;
        }
    }

    // Matches ms::CharWriter::PrintGlyph's static texture cache at 0x80497EC8
    // ({0, pTexture, minFilter, magFilter}), cleared by SetupGX (0x8006EEEC).
    // Exact RSBE01 rev 2 GX addresses called by PrintGlyph (0x8007020C..0x80070240).
    static int findOrInitSheet(const void* texture, u32 texFormat, u16 texWidth, u16 texHeight)
    {
        GlyphCache* c = s_glyphCache;
        for (u32 i = 0; i < c->sheetCount; i++)
        {
            if (c->sheets[i].texture == texture)
            {
                return static_cast<int>(i);
            }
        }
        if (c->sheetCount >= kMaxSheets)
        {
            return -1;
        }
        typedef void (*InitTexObjFn)(GXTexObj*, void*, u16, u16, GXTexFmt, GXTexWrapMode, GXTexWrapMode, GXBool);
        TexSheet& s = c->sheets[c->sheetCount];
        s.texture = texture;
        reinterpret_cast<InitTexObjFn>(addrs::dol::kGxInitTexObj)(&s.obj, const_cast<void*>(texture), texWidth, texHeight,
                                                   static_cast<GXTexFmt>(texFormat), GX_CLAMP, GX_CLAMP, false);
        GXInitTexObjLOD(&s.obj, static_cast<GXTexFilter>(c->glyphMinF),
                        static_cast<GXTexFilter>(c->glyphMagF), 0.0f, 0.0f, 0.0f, false,
                        false, GX_ANISO_1);
        return static_cast<int>(c->sheetCount++);
    }

    static void ensureGlyph(u8 code)
    {
        GlyphCache* c = s_glyphCache;
        u8 idx = static_cast<u8>(code - kGlyphFirst);
        if ((c->haveGlyph[idx >> 3] & (1 << (idx & 7))) != 0)
        {
            return;
        }
        u32 rawWords[6];
        u8* raw = reinterpret_cast<u8*>(rawWords);
        typedef void (*GetGlyph)(void* font, void* glyph, u16 code);
        GetGlyph get = *reinterpret_cast<GetGlyph*>(*reinterpret_cast<u32*>(kSystemFont) + 0x50);
        get(kSystemFont, raw, code);
        Glyph& g = c->glyphs[idx];
        const void* texture = *reinterpret_cast<const void* const*>(raw + 0);
        g.left = static_cast<s8>(raw[4]);
        u8 gw = raw[5];
        g.width = gw;
        g.advance = static_cast<s8>(raw[6]);
        u8 gh = raw[7];
        g.height = gh;
        u32 texFormat = *reinterpret_cast<const u32*>(raw + 8);
        u16 tw = *reinterpret_cast<const u16*>(raw + 12);
        u16 th = *reinterpret_cast<const u16*>(raw + 14);
        u16 cx = *reinterpret_cast<const u16*>(raw + 16);
        u16 cy = *reinterpret_cast<const u16*>(raw + 18);
        g.u0 = glyphTexCoord(cx, tw);
        g.v0 = glyphTexCoord(cy, th);
        g.u1 = glyphTexCoord(cx + gw, tw);
        g.v1 = glyphTexCoord(cy + gh, th);
        g.sheetIdx = gw != 0 ? static_cast<s8>(findOrInitSheet(texture, texFormat, tw, th)) : -1;
        g.pad = 0;
        c->haveGlyph[idx >> 3] |= static_cast<u8>(1 << (idx & 7));
    }

    static void syncDispAdvCache()
    {
        GlyphCache* c = s_glyphCache;
        u32 resource = *reinterpret_cast<const u32*>(reinterpret_cast<u32>(kDisplayFont) + 0x10);
        if (resource != c->dispResource)
        {
            for (u32 i = 0; i < sizeof(c->haveDispAdv); i++)
            {
                c->haveDispAdv[i] = 0;
            }
            c->dispResource = resource;
        }
    }

    static void ensureDispAdv(u8 code)
    {
        GlyphCache* c = s_glyphCache;
        u8 idx = static_cast<u8>(code - kGlyphFirst);
        if ((c->haveDispAdv[idx >> 3] & (1 << (idx & 7))) != 0)
        {
            return;
        }
        u32 rawWords[6];
        u8* raw = reinterpret_cast<u8*>(rawWords);
        typedef void (*GetGlyph)(void* font, void* glyph, u16 code);
        GetGlyph get = *reinterpret_cast<GetGlyph*>(*reinterpret_cast<u32*>(kDisplayFont) + 0x50);
        get(kDisplayFont, raw, code);
        c->dispAdvance[idx] = static_cast<s8>(raw[6]);
        c->haveDispAdv[idx >> 3] |= static_cast<u8>(1 << (idx & 7));
    }

    static void bindSheet(int sheetIdx)
    {
        GlyphCache* c = s_glyphCache;
        volatile u32* loaded = reinterpret_cast<volatile u32*>(addrs::dol::kCharWriterTexCache);
        const TexSheet& s = c->sheets[sheetIdx];
        u32 texAddr = reinterpret_cast<u32>(s.texture);
        if (loaded[0] == 0 && loaded[1] == texAddr && loaded[2] == c->glyphMinF && loaded[3] == c->glyphMagF)
        {
            return;
        }
        GXLoadTexObj(&s.obj, GX_TEXMAP0);
        loaded[0] = 0;
        loaded[1] = texAddr;
        loaded[2] = c->glyphMinF;
        loaded[3] = c->glyphMagF;
    }

    static inline void emitGlyphQuad(const Glyph& g, float curX, float y, Rgba color, float sx, float sy, float mx,
                                     float mw)
    {
        float x0 = curX + mw * (sx * (static_cast<float>(g.left) * mx));
        float x1 = x0 + mw * (sx * (static_cast<float>(g.width) * mx));
        float y1 = y + sy * (static_cast<float>(g.height) * mx);
        WGPIPE.f = x0;
        WGPIPE.f = y;
        WGPIPE.f = 0.0f;
        WGPIPE.ui = color;
        WGPIPE.us = g.u0;
        WGPIPE.us = g.v0;
        WGPIPE.f = x1;
        WGPIPE.f = y;
        WGPIPE.f = 0.0f;
        WGPIPE.ui = color;
        WGPIPE.us = g.u1;
        WGPIPE.us = g.v0;
        WGPIPE.f = x1;
        WGPIPE.f = y1;
        WGPIPE.f = 0.0f;
        WGPIPE.ui = color;
        WGPIPE.us = g.u1;
        WGPIPE.us = g.v1;
        WGPIPE.f = x0;
        WGPIPE.f = y1;
        WGPIPE.f = 0.0f;
        WGPIPE.ui = color;
        WGPIPE.us = g.u0;
        WGPIPE.us = g.v1;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static float drawBatched(ms::CharWriter& w, float x, float y, const char* str, Rgba color, float sx, float sy,
                             bool tabular = false, bool draw = true, float maxW = 0.0f, Rgba shadowColor = 0u,
                             float shDx = 0.0f, float shDy = 0.0f)
    {
        syncGlyphCache(w);
        float mx = w.m_104;
        float mw = w.m_unknownFontWidthModifier;
        float cellW = 0.0f;
        if (tabular)
        {
            u8 maxAdv = s_glyphCache->digitMaxAdv;
            if (maxAdv == 0)
            {
                for (u8 d = '0'; d <= '9'; d++)
                {
                    ensureGlyph(d);
                    s8 adv = s_glyphCache->glyphs[d - kGlyphFirst].advance;
                    if (adv > 0 && static_cast<u8>(adv) > maxAdv)
                    {
                        maxAdv = static_cast<u8>(adv);
                    }
                }
                s_glyphCache->digitMaxAdv = maxAdv;
            }
            cellW = mw * (sx * (static_cast<float>(maxAdv) * mx));
        }
        float curX = x;
        const char* p = str;
        bool firstChunk = true;
        while (*p != '\0')
        {
            if (static_cast<u32>(static_cast<u8>(*p) - kGlyphFirst) >= kGlyphCodes)
            {
                if (draw)
                {
                    w.SetTextColor(nw4r::ut::Color(color));
                    w.SetScale(sx, sy);
                    w.SetCursor(curX, y, 0.0f);
                    w.Print(static_cast<u8>(*p));
                    curX = w.GetCursorX();
                }
                firstChunk = false;
                p++;
                continue;
            }
            // Group up to kBatchChars ASCII glyphs by cached texture sheet so
            // multi-page fonts switch textures at most once per page per string.
            float xs[kBatchChars];
            u8 codes[kBatchChars];
            u16 sheetCounts[kMaxSheets];
            u32 sheetMask = 0;
            int count = 0;
            while (*p != '\0' && count < kBatchChars)
            {
                u8 c = static_cast<u8>(*p);
                if (static_cast<u32>(c - kGlyphFirst) >= kGlyphCodes)
                {
                    break;
                }
                u8 idx = static_cast<u8>(c - kGlyphFirst);
                ensureGlyph(c);
                const Glyph& g = s_glyphCache->glyphs[idx];
                bool isPct = tabular && c == '%';
                float adv = mw * ((isPct ? (sx * 0.8f) : sx) * (static_cast<float>(g.advance) * mx));
                float gx = curX;
                if (tabular && c >= '0' && c <= '9')
                {
                    float off = (cellW - adv) * 0.5f;
                    if (off > 0.0f)
                    {
                        gx += off;
                    }
                    adv = cellW;
                }
                if (draw && g.width != 0)
                {
                    int sh = g.sheetIdx;
                    if (sh < 0)
                    {
                        break;
                    }
                    if ((sheetMask & (1u << sh)) == 0)
                    {
                        sheetMask |= (1u << sh);
                        sheetCounts[sh] = 0;
                    }
                    xs[count] = gx;
                    codes[count] = isPct ? static_cast<u8>(idx | 0x80u) : idx;
                    sheetCounts[sh]++;
                    count++;
                }
                curX += adv;
                p++;
            }
            if (!draw)
            {
                continue;
            }
            if (count == 0)
            {
                if (*p != '\0' && static_cast<u32>(static_cast<u8>(*p) - kGlyphFirst) < kGlyphCodes)
                {
                    // Sheet table full: fall back to CharWriter::Print for this char.
                    w.SetTextColor(nw4r::ut::Color(color));
                    w.SetScale(sx, sy);
                    w.SetCursor(curX, y, 0.0f);
                    w.Print(static_cast<u8>(*p));
                    curX = w.GetCursorX();
                    p++;
                }
                firstChunk = false;
                continue;
            }
            float drawSx = sx;
            if (firstChunk && maxW > 0.0f && *p == '\0')
            {
                float measuredW = curX - x;
                if (measuredW > maxW && measuredW > 0.0f)
                {
                    float ratio = maxW / measuredW;
                    drawSx = sx * ratio;
                    for (int i = 0; i < count; i++)
                    {
                        xs[i] = x + (xs[i] - x) * ratio;
                    }
                    curX = x + maxW;
                }
            }
            // Draw the currently loaded sheet first (if present) to skip a GXLoadTexObj.
            volatile u32* loaded = reinterpret_cast<volatile u32*>(addrs::dol::kCharWriterTexCache);
            int firstSheet = -1;
            if (loaded[0] == 0)
            {
                u32 activeTex = loaded[1];
                for (u32 sh = 0; sh < s_glyphCache->sheetCount; sh++)
                {
                    if ((sheetMask & (1u << sh)) != 0
                        && reinterpret_cast<u32>(s_glyphCache->sheets[sh].texture) == activeTex)
                    {
                        firstSheet = static_cast<int>(sh);
                        break;
                    }
                }
            }
            bool hasShadow = shadowColor != 0u;
            bool splitPasses = hasShadow && (sheetMask & (sheetMask - 1u)) != 0u;
            int phases = splitPasses ? 2 : 1;
            u32 allSheets = sheetMask;
            for (int phase = 0; phase < phases; phase++)
            {
                u32 rem = allSheets;
                bool emitSh = hasShadow && (!splitPasses || phase == 0);
                bool emitFg = !splitPasses || phase == 1;
                u16 vertsPerGlyph = static_cast<u16>((emitSh && emitFg) ? 8u : 4u);
                for (int pass = 0; rem != 0; pass++)
                {
                    int sh = (phase == 0 && pass == 0) ? firstSheet : -1;
                    if (sh < 0 || (rem & (1u << sh)) == 0)
                    {
                        sh = 0;
                        while ((rem & (1u << sh)) == 0)
                        {
                            sh++;
                        }
                    }
                    rem &= ~(1u << sh);
                    bindSheet(sh);
                    GXBegin(GX_QUADS, GX_VTXFMT0, static_cast<u16>(sheetCounts[sh] * vertsPerGlyph));
                    if (emitSh)
                    {
                        for (int i = 0; i < count; i++)
                        {
                            bool isPct = (codes[i] & 0x80u) != 0u;
                            const Glyph& g = s_glyphCache->glyphs[codes[i] & 0x7Fu];
                            if (g.sheetIdx == sh)
                            {
                                emitGlyphQuad(g, xs[i] + shDx, (isPct ? (y + 4.0f * sy) : y) + shDy, shadowColor,
                                              isPct ? (drawSx * 0.8f) : drawSx, isPct ? (sy * 0.8f) : sy, mx, mw);
                            }
                        }
                    }
                    if (emitFg)
                    {
                        for (int i = 0; i < count; i++)
                        {
                            bool isPct = (codes[i] & 0x80u) != 0u;
                            const Glyph& g = s_glyphCache->glyphs[codes[i] & 0x7Fu];
                            if (g.sheetIdx == sh)
                            {
                                emitGlyphQuad(g, xs[i], isPct ? (y + 4.0f * sy) : y, color,
                                              isPct ? (drawSx * 0.8f) : drawSx, isPct ? (sy * 0.8f) : sy, mx, mw);
                            }
                        }
                    }
                }
            }
            firstChunk = false;
        }
        return curX;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
#else
    // The menu module and PC host tests hand characters to CharWriter::Print.
    static void print(ms::CharWriter& w, u8 code)
    {
        w.Print(code);
    }
#endif

    float lineHeight(float scale)
    {
        if (!fontLoaded())
        {
            return 0.0f;
        }
        ms::CharWriter& w = writer();
        w.m_font = kSystemFont;
        w.SetScale(scale, scale);
        return w.GetFontHeight();
    }

    // Hardware GX TEV alpha-slope tightening for Brawl's I4 bitmap fonts
    // (0x80497E44 SystemFont & 0x80497DA4 DisplayFont without edge pass).
    // Bilinear filtering smears a 1-texel alpha ramp over 3-4 pixels at 2x-4x
    // internal resolution; Stage 0 maps TEXA -> clamp(2 * TEXA - 0.5, 0, 1)
    // (preserving the exact 0.5 stroke midpoint and smooth AA on 480p/480i
    // while halving bilinear halo width at high IR), then Stage 1 modulates
    // by vertex alpha (RASA).
    static inline void applyCrispTextTev()
    {
#ifdef __MWERKS__
        GXSetNumTevStages(2);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_TEXA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_SUBHALF, GX_CS_SCALE_1, TRUE, GX_TEVPREV);

        GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GXSetTevSwapMode(GX_TEVSTAGE1, GX_TEV_SWAP0, GX_TEV_SWAP0);
        GXSetTevDirect(GX_TEVSTAGE1);
        GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
        GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_APREV, GX_CA_RASA, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, TRUE, GX_TEVPREV);
#endif
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void ensureTextGx(ms::CharWriter& w)
    {
        if (!textStateKept() || TM_PERF_LEGACY())
        {
            prepare();
            w.SetupGX();
            GXSetZMode(false, GX_ALWAYS, false);
            applyCrispTextTev();
            keepTextState();
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    float text(float x, float y, const char* text, Rgba color, float scaleX, float scaleY)
    {
        if (!fontLoaded())
        {
            return x;
        }
        ms::CharWriter& w = writer();
        w.m_font = kSystemFont;
        // The writer's setup covers the TEV stages, blending and its vertex
        // format; the rest (matrix, culling, alpha test) comes from ours.
        // Texts drawn one after another share it.
        ensureTextGx(w);
#ifdef TM_MODULE_MAIN
        TM_PERF_COUNT(kCountTexts, 1);
        const char* first = text;
#endif
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
        if (s_glyphCache != NULL && !w.m_isFixedWidth && w._76[0] == 0 && w.m_edgeWidth == 0.0f && !TM_PERF_LEGACY())
        {
            float endX = drawBatched(w, x, y, text, color, scaleX * xScale(), scaleY);
            while (*text != '\0')
            {
                text++;
            }
            TM_PERF_COUNT(kCountChars, text - first);
            return endX;
        }
        // Rgba is 0xRRGGBBAA, the byte order of nw4r::ut::Color's u32 form.
        w.SetTextColor(nw4r::ut::Color(color));
        w.SetScale(scaleX * xScale(), scaleY);
        w.SetCursor(x, y, 0.0f);
        for (; *text != '\0'; text++)
        {
            w.Print(static_cast<u8>(*text));
        }
#else
        w.SetTextColor(nw4r::ut::Color(color));
        w.SetScale(scaleX * xScale(), scaleY);
        w.SetCursor(x, y, 0.0f);
        for (; *text != '\0'; text++)
        {
            print(w, static_cast<u8>(*text));
        }
#endif
#ifdef TM_MODULE_MAIN
        TM_PERF_COUNT(kCountChars, text - first);
#endif
        return w.GetCursorX();
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    float text(float x, float y, const char* str, Rgba color, float scale)
    {
        return text(x, y, str, color, scale, scale);
    }
#ifdef TM_MODULE_MAIN
#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static float tabularPass(float x, float y, const char* str, Rgba color, float scaleX, float scaleY, bool draw)
    {
        if (!fontLoaded() || str == NULL || *str == '\0')
        {
            return draw ? x : 0.0f;
        }
#ifdef __MWERKS__
        ms::CharWriter& w = writer();
        w.m_font = kSystemFont;
        if (s_glyphCache != NULL && !w.m_isFixedWidth && w._76[0] == 0 && w.m_edgeWidth == 0.0f && !TM_PERF_LEGACY())
        {
            bool allAscii = true;
            u32 len = 0;
            for (const char* q = str; *q != '\0'; q++, len++)
            {
                if (static_cast<u32>(static_cast<u8>(*q) - kGlyphFirst) >= kGlyphCodes)
                {
                    allAscii = false;
                }
            }
            if (draw || allAscii)
            {
                if (draw)
                {
                    ensureTextGx(w);
                    TM_PERF_COUNT(kCountTexts, 1);
                    TM_PERF_COUNT(kCountChars, len);
                }
                return drawBatched(w, draw ? x : 0.0f, y, str, color, scaleX * xScale(), scaleY, true, draw);
            }
        }
        return draw ? text(x, y, str, color, scaleX, scaleY) : textWidth(str, scaleX);
#else
        char one[2] = {0, 0};
        float cellW = 0.0f;
        bool needsTab = false;
        for (const char* q = str; *q != '\0'; q++)
        {
            if ((*q >= '0' && *q <= '9') || *q == '%')
            {
                needsTab = true;
                break;
            }
        }
        if (!needsTab)
        {
            return draw ? text(x, y, str, color, scaleX, scaleY) : textWidth(str, scaleX);
        }
        for (char d = '0'; d <= '9'; d++)
        {
            one[0] = d;
            float w = textWidth(one, scaleX);
            if (w > cellW) cellW = w;
        }
        if (draw)
        {
            ms::CharWriter& w = writer();
            w.m_font = kSystemFont;
            w.SetTextColor(nw4r::ut::Color(color));
            w.SetScale(scaleX * xScale(), scaleY);
            w.SetCursor(x, y, 0.0f);
            float curX = x;
            for (const char* p = str; *p != '\0'; p++)
            {
                char c = *p;
                if (c >= '0' && c <= '9')
                {
                    bool known = false;
                    float adv = host::canvas::advance(static_cast<unsigned char>(c), known) * (scaleX * xScale());
                    float target = curX + cellW;
                    w.m_xPos = target - adv;
                    w.Print(static_cast<u8>(c));
                    curX = target;
                }
                else if (c == '%')
                {
                    w.m_xPos = curX;
                    w.SetScale(scaleX * 0.8f * xScale(), scaleY * 0.8f);
                    w.Print(static_cast<u8>(c));
                    curX = w.GetCursorX();
                    w.SetScale(scaleX * xScale(), scaleY);
                }
                else
                {
                    w.m_xPos = curX;
                    w.Print(static_cast<u8>(c));
                    curX = w.GetCursorX();
                }
            }
            return curX;
        }
        float curX = 0.0f;
        for (const char* p = str; *p != '\0'; p++)
        {
            char c = *p;
            one[0] = c;
            if (c >= '0' && c <= '9')
            {
                curX += cellW;
            }
            else
            {
                curX += textWidth(one, c == '%' ? (scaleX * 0.8f) : scaleX);
            }
        }
        return curX;
#endif
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    float textTabularWidth(const char* str, float scale)
    {
        return tabularPass(0.0f, 0.0f, str, 0u, scale, scale, false);
    }

    float textTabular(float x, float y, const char* str, Rgba color, float scaleX, float scaleY)
    {
        return tabularPass(x, y, str, color, scaleX, scaleY, true);
    }

    float textTabular(float x, float y, const char* str, Rgba color, float scale)
    {
        return tabularPass(x, y, str, color, scale, scale, true);
    }

    float textTabularShadowFit(float x, float y, float maxW, const char* str, Rgba color, Rgba shadowColor,
                               float scale, float shDx, float shDy)
    {
        if (!fontLoaded() || str == NULL || *str == '\0')
        {
            return x;
        }
#ifdef __MWERKS__
        ms::CharWriter& w = writer();
        w.m_font = kSystemFont;
        if (s_glyphCache != NULL && !w.m_isFixedWidth && w._76[0] == 0 && w.m_edgeWidth == 0.0f && !TM_PERF_LEGACY())
        {
            bool allAscii = true;
            u32 len = 0;
            for (const char* q = str; *q != '\0'; q++, len++)
            {
                if (static_cast<u32>(static_cast<u8>(*q) - kGlyphFirst) >= kGlyphCodes)
                {
                    allAscii = false;
                    break;
                }
            }
            if (allAscii && len <= kBatchChars)
            {
                ensureTextGx(w);
                TM_PERF_COUNT(kCountTexts, shadowColor != 0u ? 2u : 1u);
                TM_PERF_COUNT(kCountChars, len * (shadowColor != 0u ? 2u : 1u));
                return drawBatched(w, x, y, str, color, scale * xScale(), scale, true, true, maxW, shadowColor, shDx,
                                   shDy);
            }
        }
#endif
        float tw = maxW > 0.0f ? textTabularWidth(str, scale) : 0.0f;
        float sx = (maxW > 0.0f && tw > maxW && tw > 0.0f) ? (scale * maxW / tw) : scale;
        if (shadowColor != 0u)
        {
            textTabular(x + shDx, y + shDy, str, shadowColor, sx, scale);
        }
        return textTabular(x, y, str, color, sx, scale);
    }
#pragma force_active reset
#endif

#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
    static void emitOutlinedPasses(ms::CharWriter& w, float x, float y, float maxW, const char* str, Rgba color,
                                   Rgba outlineColor, float scale, float ox, float oy, bool& handled, float& endX)
    {
        handled = false;
        syncGlyphCache(w);
        float mx = w.m_104;
        float mw = w.m_unknownFontWidthModifier;
        float baseSx = scale * xScale();

        float xs[kBatchChars];
        u8 codes[kBatchChars];
        u16 sheetCounts[kMaxSheets];
        u32 sheetMask = 0;
        int count = 0;
        int totalChars = 0;
        float curX = x;
        for (const char* p = str; *p != '\0'; p++)
        {
            u8 c = static_cast<u8>(*p);
            if (static_cast<u32>(c - kGlyphFirst) >= kGlyphCodes)
            {
                return;
            }
            u8 idx = static_cast<u8>(c - kGlyphFirst);
            ensureGlyph(c);
            const Glyph& g = s_glyphCache->glyphs[idx];
            if (g.width != 0)
            {
                if (count >= kBatchChars || g.sheetIdx < 0)
                {
                    return;
                }
                int sh = g.sheetIdx;
                if ((sheetMask & (1u << sh)) == 0)
                {
                    sheetMask |= (1u << sh);
                    sheetCounts[sh] = 0;
                }
                xs[count] = curX;
                codes[count] = idx;
                sheetCounts[sh]++;
                count++;
            }
            curX += mw * (baseSx * (static_cast<float>(g.advance) * mx));
            totalChars++;
        }
        handled = true;
        if (count == 0)
        {
            endX = curX;
            return;
        }
        float sx = baseSx;
        float measuredW = curX - x;
        if (maxW > 0.0f && measuredW > maxW)
        {
            sx = baseSx * (maxW / measuredW);
            curX = x;
            int ci = 0;
            for (const char* p = str; *p != '\0'; p++)
            {
                u8 idx = static_cast<u8>(static_cast<u8>(*p) - kGlyphFirst);
                const Glyph& g = s_glyphCache->glyphs[idx];
                if (g.width != 0)
                {
                    xs[ci++] = curX;
                }
                curX += mw * (sx * (static_cast<float>(g.advance) * mx));
            }
        }
        endX = curX;

        ensureTextGx(w);

        // Pass 1: all 4 outline offsets before any fill pass (exact painter's order).
        for (int phase = 0; phase < 2; phase++)
        {
            u32 rem = sheetMask;
            volatile u32* loaded = reinterpret_cast<volatile u32*>(addrs::dol::kCharWriterTexCache);
            int firstSheet = -1;
            if (loaded[0] == 0)
            {
                u32 activeTex = loaded[1];
                for (u32 sh = 0; sh < s_glyphCache->sheetCount; sh++)
                {
                    if ((rem & (1u << sh)) != 0
                        && reinterpret_cast<u32>(s_glyphCache->sheets[sh].texture) == activeTex)
                    {
                        firstSheet = static_cast<int>(sh);
                        break;
                    }
                }
            }
            for (int pass = 0; rem != 0; pass++)
            {
                int sh = firstSheet;
                if (pass > 0 || sh < 0)
                {
                    sh = 0;
                    while ((rem & (1u << sh)) == 0)
                    {
                        sh++;
                    }
                }
                rem &= ~(1u << sh);
                bindSheet(sh);
                if (phase == 0)
                {
                    GXBegin(GX_QUADS, GX_VTXFMT0, static_cast<u16>(sheetCounts[sh] * 16));
                    for (int i = 0; i < count; i++)
                    {
                        const Glyph& g = s_glyphCache->glyphs[codes[i]];
                        if (g.sheetIdx == sh)
                        {
                            float gx = xs[i];
                            emitGlyphQuad(g, gx - ox, y, outlineColor, sx, scale, mx, mw);
                            emitGlyphQuad(g, gx + ox, y, outlineColor, sx, scale, mx, mw);
                            emitGlyphQuad(g, gx, y - oy, outlineColor, sx, scale, mx, mw);
                            emitGlyphQuad(g, gx, y + oy, outlineColor, sx, scale, mx, mw);
                        }
                    }
                }
                else
                {
                    GXBegin(GX_QUADS, GX_VTXFMT0, static_cast<u16>(sheetCounts[sh] * 4));
                    for (int i = 0; i < count; i++)
                    {
                        const Glyph& g = s_glyphCache->glyphs[codes[i]];
                        if (g.sheetIdx == sh)
                        {
                            emitGlyphQuad(g, xs[i], y, color, sx, scale, mx, mw);
                        }
                    }
                }
            }
        }
        TM_PERF_COUNT(kCountTexts, 5);
        TM_PERF_COUNT(kCountChars, static_cast<u32>(totalChars) * 5u);
    }
#endif

    float textOutlinedFit(float x, float y, float maxW, const char* str, Rgba color, Rgba outlineColor, float scale,
                          float ox, float oy)
    {
        if (!fontLoaded() || str == NULL || *str == '\0')
        {
            return x;
        }
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
        ms::CharWriter& w = writer();
        w.m_font = kSystemFont;
        if (s_glyphCache != NULL && !w.m_isFixedWidth && w._76[0] == 0 && w.m_edgeWidth == 0.0f && !TM_PERF_LEGACY())
        {
            bool handled = false;
            float endX = x;
            emitOutlinedPasses(w, x, y, maxW, str, color, outlineColor, scale, ox, oy, handled, endX);
            if (handled)
            {
                return endX;
            }
        }
#endif
        float textW = maxW > 0.0f ? textWidth(str, scale) : 0.0f;
        float sx = (maxW > 0.0f && textW > maxW && textW > 0.0f) ? (scale * maxW / textW) : scale;
        text(x - ox, y, str, outlineColor, sx, scale);
        text(x + ox, y, str, outlineColor, sx, scale);
        text(x, y - oy, str, outlineColor, sx, scale);
        text(x, y + oy, str, outlineColor, sx, scale);
        return text(x, y, str, color, sx, scale);
    }

    float displayText(float x, float y, const char* str, Rgba topColor, Rgba botColor, float scaleX, float scaleY,
                      float edgeWidth, Rgba edgeColor)
    {
        bool haveDisp = displayFontLoaded();
        bool haveSys = fontLoaded();
        if ((!haveDisp && !haveSys) || str == NULL || *str == '\0')
        {
            return x;
        }
        // Cap-height ratio: DisplayFont caps are 27px starting at +2px;
        // SystemFont caps are 15px starting at +5px. Scaling SystemFont by
        // 27/15 = 1.8 and shifting y by (2 - 5 * 1.8) * scaleY = -7 * scaleY
        // aligns capitals to the exact same top and bottom pixels.
        static const float kSysMul = 1.8f;
        static const float kSysYShift = -7.0f;

        ms::CharWriter& w = writer();
        bool firstDisp = haveDisp && displayHasChar(static_cast<u8>(*str));
        w.m_font = (firstDisp || !haveSys) ? kDisplayFont : kSystemFont;
        // Edge-outlined displayText relies on CharWriter's native TEV setup, so
        // re-run SetupGX whenever edgeWidth > 0 and drop cached text state after.
        if (edgeWidth > 0.0f || !textStateKept() || TM_PERF_LEGACY())
        {
            prepare();
            w.SetupGX();
            GXSetZMode(false, GX_ALWAYS, false);
            if (edgeWidth <= 0.0f)
            {
                applyCrispTextTev();
                keepTextState();
            }
            else
            {
                forgetState();
            }
        }
        w.SetTextColor(nw4r::ut::Color(topColor));
        if (botColor != topColor)
        {
            w.m_colorRect.m_bottomLeft = nw4r::ut::Color(botColor);
            w.m_colorRect.m_bottomRight = nw4r::ut::Color(botColor);
        }
        if (edgeWidth > 0.0f)
        {
            w.SetEdge(edgeWidth, nw4r::ut::Color(edgeColor));
        }

        float curX = x;
        float sxBase = scaleX * xScale();
        int activeFont = -1; // 1 = display, 0 = system
        for (const char* p = str; *p != '\0'; p++)
        {
            u8 c = static_cast<u8>(*p);
            int wantDisp = (haveDisp && displayHasChar(c)) ? 1 : 0;
            if (!wantDisp && !haveSys)
            {
                continue;
            }
            if (wantDisp != activeFont)
            {
                activeFont = wantDisp;
                if (wantDisp)
                {
                    w.m_font = kDisplayFont;
                    w.SetScale(sxBase, scaleY);
                    w.SetCursor(curX, y, 0.0f);
                }
                else
                {
                    w.m_font = kSystemFont;
                    w.SetScale(sxBase * kSysMul, scaleY * kSysMul);
                    w.SetCursor(curX, y + kSysYShift * scaleY, 0.0f);
                }
            }
            w.Print(c);
            curX = w.GetCursorX();
        }
        if (edgeWidth > 0.0f)
        {
            w.SetEdge(0.0f, nw4r::ut::Color(0));
        }
        w.m_font = kSystemFont;
        return curX;
    }

    float displayText(float x, float y, const char* str, Rgba color, float scale)
    {
        return displayText(x, y, str, color, color, scale, scale, 0.0f, 0);
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    float displayTextWidth(const char* str, float scale)
    {
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
        if (s_glyphCache != NULL && !TM_PERF_LEGACY())
        {
            if (str == NULL || *str == '\0')
            {
                return 0.0f;
            }
            bool haveDisp = displayFontLoaded();
            bool haveSys = fontLoaded();
            if (!haveDisp && !haveSys)
            {
                return 0.0f;
            }
            ms::CharWriter& w = writer();
            if (!w.m_isFixedWidth)
            {
                if (haveSys)
                {
                    syncGlyphCache(w);
                }
                if (haveDisp)
                {
                    syncDispAdvCache();
                }
                float sxBase = scale * xScale();
                float sxSys = sxBase * 1.8f;
                float mx = w.m_104;
                float mw = w.m_unknownFontWidthModifier;
                float width = 0.0f;
                bool allAscii = true;
                for (const char* p = str; *p != '\0'; p++)
                {
                    u8 c = static_cast<u8>(*p);
                    if (static_cast<u32>(c - kGlyphFirst) >= kGlyphCodes)
                    {
                        allAscii = false;
                        break;
                    }
                    if (haveDisp && displayHasChar(c))
                    {
                        ensureDispAdv(c);
                        width += mw * (sxBase * (static_cast<float>(s_glyphCache->dispAdvance[c - kGlyphFirst]) * mx));
                    }
                    else if (haveSys)
                    {
                        ensureGlyph(c);
                        width += mw * (sxSys * (static_cast<float>(s_glyphCache->glyphs[c - kGlyphFirst].advance) * mx));
                    }
                }
                if (allAscii)
                {
                    return width;
                }
            }
        }
#endif
        const float offScreen = -2000.0f;
        return displayText(offScreen, offScreen, str, 0, 0, scale, scale, 0.0f, 0) - offScreen;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

#ifdef TM_MODULE_MAIN
#if !defined(__MWERKS__)
    // Widths measured lately (used on host tests; on Wii the glyph cache
    // computes ASCII widths directly without touching GX).
    enum { kWidthCache = 32, kWidthText = 48 };
    struct CachedWidth {
        float scale;
        float xScale;
        float width;
        char text[kWidthText];
    };
    static CachedWidth s_cache[kWidthCache];
    static u32 s_cacheNext = 0;

    static bool sameText(const char* a, const char* b)
    {
        for (; *a == *b; a++, b++)
        {
            if (*a == '\0')
            {
                return true;
            }
        }
        return false;
    }
#endif

    float textWidth(const char* str, float scale)
    {
#ifdef __MWERKS__
        if (s_glyphCache != NULL && !TM_PERF_LEGACY())
        {
            if (!fontLoaded())
            {
                return 0.0f;
            }
            ms::CharWriter& w = writer();
            if (!w.m_isFixedWidth)
            {
                syncGlyphCache(w);
                float sx = scale * xScale();
                float mx = w.m_104;
                float mw = w.m_unknownFontWidthModifier;
                float width = 0.0f;
                bool allAscii = true;
                for (const char* p = str; *p != '\0'; p++)
                {
                    u8 c = static_cast<u8>(*p);
                    if (static_cast<u32>(c - kGlyphFirst) >= kGlyphCodes)
                    {
                        allAscii = false;
                        break;
                    }
                    ensureGlyph(c);
                    width += mw * (sx * (static_cast<float>(s_glyphCache->glyphs[c - kGlyphFirst].advance) * mx));
                }
                if (allAscii)
                {
                    return width;
                }
            }
        }
#endif
#if !defined(__MWERKS__)
        u32 len = 0;
        while (str[len] != '\0' && len < kWidthText)
        {
            len++;
        }
        bool cacheable = len < kWidthText && fontLoaded() && !TM_PERF_LEGACY();
        if (cacheable)
        {
            for (u32 i = 0; i < kWidthCache; i++)
            {
                const CachedWidth& c = s_cache[i];
                if (c.scale == scale && c.xScale == xScale() && c.text[0] != '\0' && sameText(c.text, str))
                {
                    return c.width;
                }
            }
        }
#ifdef TM_MODULE_MAIN
        TM_PERF_COUNT(kCountWidths, 1);
#endif
        const float offScreen = -2000.0f;
        float width = text(offScreen, offScreen, str, 0, scale) - offScreen;
        if (cacheable && len > 0)
        {
            CachedWidth& c = s_cache[s_cacheNext];
            s_cacheNext = (s_cacheNext + 1) % kWidthCache;
            c.scale = scale;
            c.xScale = xScale();
            c.width = width;
            for (u32 i = 0; i <= len; i++)
            {
                c.text[i] = str[i];
            }
        }
        return width;
#else
        const float offScreen = -2000.0f;
        return text(offScreen, offScreen, str, 0, scale) - offScreen;
#endif
    }
#else
    // The menu module measures few texts a frame: no cache.
    float textWidth(const char* str, float scale)
    {
        const float offScreen = -2000.0f;
        return text(offScreen, offScreen, str, 0, scale) - offScreen;
    }
#endif

#if !(defined(TM_MODULE_MAIN) && defined(__MWERKS__))
    static float* widthSlots()
    {
        return s_widths;
    }
#endif

    void textBox(int slot, float x, float y, const char* str, Rgba color, Rgba box, float scale, bool centre)
    {
        float* widths = widthSlots();
        if (widths == NULL || slot < 0 || slot >= kTextSlots)
        {
            return;
        }
        const float pad = 6.0f;
        float w = widths[slot];
        float left = centre ? x - w * 0.5f : x;
        if (w > 0.0f)
        {
            fillRect(left - pad, y, w + 2 * pad, lineHeight(scale) + 3.0f, box);
        }
        text(left + xScale(), y + 1.0f, str, 0x000000D4u, scale);
        widths[slot] = text(left, y, str, color, scale) - left;
    }

    void forgetWidths()
    {
        float* widths = widthSlots();
        if (widths == NULL)
        {
            return;
        }
        for (int i = 0; i < kTextSlots; i++)
        {
            widths[i] = 0.0f;
        }
    }

    void textAttach()
    {
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
        if (s_glyphCache == NULL)
        {
            s_glyphCache = static_cast<GlyphCache*>(game::allocNetworkZero(static_cast<u32>(sizeof(GlyphCache))));
        }
#endif
    }

    void textDetach()
    {
#if defined(TM_MODULE_MAIN) && defined(__MWERKS__)
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_glyphCache));
#endif
    }
}
}

#if defined(TM_PERF) && defined(TM_MODULE_MAIN)
#include <OS/OSTime.h>

namespace tm {
namespace gfx {
    // Times 200 characters printed off screen, 200 glyph lookups alone (the
    // font's virtual call that Print makes first), and 50 shape setups.
    void perfTextCalibrate(u32* t)
    {
        t[0] = t[1] = t[2] = 0;
        if (!fontLoaded())
        {
            return;
        }
        begin();
        ms::CharWriter& w = writer();
        w.m_font = kSystemFont;
        w.SetScale(0.5f, 0.5f);
        w.SetCursor(-2000.0f, -2000.0f, 0.0f);
        prepare();
        w.SetupGX();
        u32 t0 = OSGetTick();
        for (int i = 0; i < 200; i++)
        {
            w.Print('A');
        }
        t[0] = OSGetTick() - t0;
        typedef void (*GetGlyph)(void* font, void* glyph, u16 code);
        GetGlyph glyph = *reinterpret_cast<GetGlyph*>(*reinterpret_cast<u32*>(kSystemFont) + 80);
        u32 out[16];
        t0 = OSGetTick();
        for (int i = 0; i < 200; i++)
        {
            glyph(kSystemFont, out, 'A');
        }
        t[1] = OSGetTick() - t0;
        t0 = OSGetTick();
        for (int i = 0; i < 50; i++)
        {
            forgetState();
            prepare();
        }
        t[2] = OSGetTick() - t0;
        end();
    }
}
}
#endif
