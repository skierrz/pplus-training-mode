#pragma once

#include <string.h>
#include <types.h>

#include "main/ui/menu_theme_core.h"

// Pure, host-testable Custom SD-Card Theme (.ini) parser for
// /Project+/tm/themes/custom.ini (and /Project+/tm/theme.ini fallback).
// Supports #RRGGBB / #RRGGBBAA / 0xRRGGBB / 0xRRGGBBAA values, line comments
// (# or ;), [section] headers, and automatic shade derivation from accent=.
namespace tm {
namespace extra {
    enum {
        kThemeIniMaxBytes = 4096,
        kThemeNameMax = 24
    };

    struct ThemeIniResult {
        ui::MenuPalette palette;
        char name[kThemeNameMax];
        u32 keysApplied;
        bool hasExplicitBot;
        bool hasExplicitSheen;
        bool hasExplicitEdge;
    };

    inline u8 themeIniClampByte(int v)
    {
        return v < 0 ? 0u : (v > 255 ? 255u : static_cast<u8>(v));
    }

    // Scales RGB channels by mul256/256 + add and replaces alpha when alphaOverride >= 0.
    inline gfx::Rgba themeIniDeriveColor(gfx::Rgba c, int mul256, int add, int alphaOverride)
    {
        int r = ((static_cast<int>((c >> 24) & 0xFFu) * mul256) >> 8) + add;
        int g = ((static_cast<int>((c >> 16) & 0xFFu) * mul256) >> 8) + add;
        int b = ((static_cast<int>((c >> 8) & 0xFFu) * mul256) >> 8) + add;
        u8 a = alphaOverride >= 0 ? themeIniClampByte(alphaOverride) : static_cast<u8>(c & 0xFFu);
        return (static_cast<u32>(themeIniClampByte(r)) << 24) | (static_cast<u32>(themeIniClampByte(g)) << 16)
               | (static_cast<u32>(themeIniClampByte(b)) << 8) | static_cast<u32>(a);
    }

    inline int themeIniHexVal(char ch)
    {
        if (ch >= '0' && ch <= '9')
        {
            return ch - '0';
        }
        if (ch >= 'a' && ch <= 'f')
        {
            return 10 + (ch - 'a');
        }
        if (ch >= 'A' && ch <= 'F')
        {
            return 10 + (ch - 'A');
        }
        return -1;
    }

    inline bool themeIniParseHexColor(const char* s, int len, gfx::Rgba& out)
    {
        if (s == NULL || len <= 0)
        {
            return false;
        }
        int i = 0;
        if (s[0] == '#')
        {
            i = 1;
        }
        else if (len >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        {
            i = 2;
        }
        int digits = len - i;
        if (digits != 6 && digits != 8)
        {
            return false;
        }
        u32 val = 0u;
        for (int k = 0; k < digits; k++)
        {
            int d = themeIniHexVal(s[i + k]);
            if (d < 0)
            {
                return false;
            }
            val = (val << 4) | static_cast<u32>(d);
        }
        if (digits == 6)
        {
            val = (val << 8) | 0xFFu;
        }
        out = val;
        return true;
    }

    inline bool themeIniKeyEq(const char* k, int kLen, const char* target)
    {
        for (int i = 0; i < kLen; i++)
        {
            char a = k[i];
            char b = target[i];
            if (b == '\0')
            {
                return false;
            }
            if (a >= 'A' && a <= 'Z')
            {
                a = static_cast<char>(a - 'A' + 'a');
            }
            if (a != b)
            {
                return false;
            }
        }
        return target[kLen] == '\0';
    }

    inline bool themeIniIsSpace(char ch)
    {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    }

    inline gfx::Rgba themeIniClampMinAlpha(gfx::Rgba c, u8 minAlpha)
    {
        u8 a = static_cast<u8>(c & 0xFFu);
        return a < minAlpha ? ((c & 0xFFFFFF00u) | static_cast<u32>(minAlpha)) : c;
    }

    // Parses an .ini theme buffer into `out`. Unspecified fields inherit the
    // clean P+ Teal dark-slate chrome, and setting `accent` / `accent_top`
    // auto-derives harmonious bottom/sheen/edge shades unless explicitly given.
    inline bool themeIniParse(const char* text, u32 bytes, ThemeIniResult& out)
    {
        out.palette = ui::menuPalette(main::kMenuAccentTeal);
        memset(out.name, 0, sizeof(out.name));
        strcpy(out.name, "SD Custom");
        out.keysApplied = 0u;
        out.hasExplicitBot = false;
        out.hasExplicitSheen = false;
        out.hasExplicitEdge = false;
        bool accentTopSet = false;

        if (text == NULL || bytes == 0u)
        {
            return false;
        }
        if (bytes > kThemeIniMaxBytes)
        {
            bytes = kThemeIniMaxBytes;
        }

        u32 pos = 0u;
        // Strip optional UTF-8 BOM (EF BB BF) from Windows/Notepad-saved .ini files.
        if (bytes >= 3u && static_cast<u8>(text[0]) == 0xEFu && static_cast<u8>(text[1]) == 0xBBu
            && static_cast<u8>(text[2]) == 0xBFu)
        {
            pos = 3u;
        }
        while (pos < bytes)
        {
            u32 lineStart = pos;
            while (pos < bytes && text[pos] != '\n')
            {
                pos++;
            }
            u32 lineEnd = pos;
            if (pos < bytes && text[pos] == '\n')
            {
                pos++;
            }

            // Trim leading whitespace.
            while (lineStart < lineEnd && themeIniIsSpace(text[lineStart]))
            {
                lineStart++;
            }
            // Trim trailing whitespace.
            while (lineEnd > lineStart && themeIniIsSpace(text[lineEnd - 1u]))
            {
                lineEnd--;
            }
            if (lineStart >= lineEnd)
            {
                continue;
            }
            char first = text[lineStart];
            if (first == '#' || first == ';' || first == '[')
            {
                continue;
            }

            // Find '=' delimiter.
            u32 eq = lineStart;
            while (eq < lineEnd && text[eq] != '=')
            {
                eq++;
            }
            if (eq >= lineEnd)
            {
                continue;
            }

            u32 kEnd = eq;
            while (kEnd > lineStart && themeIniIsSpace(text[kEnd - 1u]))
            {
                kEnd--;
            }
            u32 vStart = eq + 1u;
            while (vStart < lineEnd && themeIniIsSpace(text[vStart]))
            {
                vStart++;
            }
            // Strip inline ';' comments (keep leading '#' for hex colors!).
            u32 vEnd = lineEnd;
            for (u32 j = vStart; j < lineEnd; j++)
            {
                if (text[j] == ';')
                {
                    vEnd = j;
                    break;
                }
                if (j > vStart && text[j] == '#' && themeIniIsSpace(text[j - 1u]))
                {
                    vEnd = j;
                    break;
                }
            }
            while (vEnd > vStart && themeIniIsSpace(text[vEnd - 1u]))
            {
                vEnd--;
            }

            int kLen = static_cast<int>(kEnd - lineStart);
            int vLen = static_cast<int>(vEnd - vStart);
            if (kLen <= 0 || vLen <= 0)
            {
                continue;
            }

            const char* kPtr = text + lineStart;
            const char* vPtr = text + vStart;
            if (themeIniKeyEq(kPtr, kLen, "name"))
            {
                int w = 0;
                for (int i = 0; i < vLen && w < kThemeNameMax - 1; i++)
                {
                    u8 ch = static_cast<u8>(vPtr[i]);
                    if (ch >= 0x20u && ch <= 0x7Eu)
                    {
                        out.name[w++] = static_cast<char>(ch);
                    }
                }
                while (w > 0 && out.name[w - 1] == ' ')
                {
                    w--;
                }
                if (w > 0)
                {
                    out.name[w] = '\0';
                }
                else
                {
                    strcpy(out.name, "SD Custom");
                }
                continue;
            }

            gfx::Rgba col = 0u;
            if (!themeIniParseHexColor(vPtr, vLen, col))
            {
                continue;
            }

            ui::MenuPalette& p = out.palette;
            if (themeIniKeyEq(kPtr, kLen, "accent") || themeIniKeyEq(kPtr, kLen, "accent_top"))
            {
                p.accentTop = col;
                accentTopSet = true;
            }
            else if (themeIniKeyEq(kPtr, kLen, "accent_bot"))
            {
                p.accentBot = col;
                out.hasExplicitBot = true;
            }
            else if (themeIniKeyEq(kPtr, kLen, "accent_sheen"))
            {
                p.accentSheen = col;
                out.hasExplicitSheen = true;
            }
            else if (themeIniKeyEq(kPtr, kLen, "accent_edge"))
            {
                p.accentEdge = col;
                out.hasExplicitEdge = true;
            }
            else if (themeIniKeyEq(kPtr, kLen, "bevel_light")) { p.bevelLight = col; }
            else if (themeIniKeyEq(kPtr, kLen, "bevel_dark")) { p.bevelDark = col; }
            else if (themeIniKeyEq(kPtr, kLen, "header_top")) { p.headerTop = col; }
            else if (themeIniKeyEq(kPtr, kLen, "header_bot")) { p.headerBot = col; }
            else if (themeIniKeyEq(kPtr, kLen, "rail_top")) { p.railTop = col; }
            else if (themeIniKeyEq(kPtr, kLen, "rail_bot")) { p.railBot = col; }
            else if (themeIniKeyEq(kPtr, kLen, "base_top")) { p.baseTop = col; }
            else if (themeIniKeyEq(kPtr, kLen, "base_bot")) { p.baseBot = col; }
            else if (themeIniKeyEq(kPtr, kLen, "desc_top")) { p.descTop = col; }
            else if (themeIniKeyEq(kPtr, kLen, "desc_bot")) { p.descBot = col; }
            else if (themeIniKeyEq(kPtr, kLen, "divider")) { p.divider = col; }
            else if (themeIniKeyEq(kPtr, kLen, "active_tab_text")) { p.activeTabText = col; }
            else if (themeIniKeyEq(kPtr, kLen, "tab_top")) { p.tabTop = col; }
            else if (themeIniKeyEq(kPtr, kLen, "tab_bot")) { p.tabBot = col; }
            else if (themeIniKeyEq(kPtr, kLen, "tab_inactive_text")) { p.tabInactiveText = col; }
            else if (themeIniKeyEq(kPtr, kLen, "muted_text")) { p.mutedText = col; }
            else if (themeIniKeyEq(kPtr, kLen, "desc_text")) { p.descText = col; }
            else
            {
                continue;
            }
            out.keysApplied++;
        }

        if (accentTopSet)
        {
            if (!out.hasExplicitBot)
            {
                out.palette.accentBot = themeIniDeriveColor(out.palette.accentTop, 196, 0, -1);
            }
            if (!out.hasExplicitSheen)
            {
                out.palette.accentSheen = themeIniDeriveColor(out.palette.accentTop, 256, 72, 0x70);
            }
            if (!out.hasExplicitEdge)
            {
                out.palette.accentEdge = themeIniDeriveColor(out.palette.accentTop, 118, 0, 0xFF);
            }
        }
        if (out.keysApplied > 0u)
        {
            // Enforce minimum alpha floors per role so malformed #RRGGBB00 values
            // can never render an invisible menu or unreadable text.
            ui::MenuPalette& p = out.palette;
            p.accentTop = themeIniClampMinAlpha(p.accentTop, 0xE0u);
            p.accentBot = themeIniClampMinAlpha(p.accentBot, 0xE0u);
            p.accentEdge = themeIniClampMinAlpha(p.accentEdge, 0xE0u);
            p.headerTop = themeIniClampMinAlpha(p.headerTop, 0xC8u);
            p.headerBot = themeIniClampMinAlpha(p.headerBot, 0xC8u);
            p.railTop = themeIniClampMinAlpha(p.railTop, 0xC8u);
            p.railBot = themeIniClampMinAlpha(p.railBot, 0xC8u);
            p.baseTop = themeIniClampMinAlpha(p.baseTop, 0xC8u);
            p.baseBot = themeIniClampMinAlpha(p.baseBot, 0xC8u);
            p.descTop = themeIniClampMinAlpha(p.descTop, 0xC8u);
            p.descBot = themeIniClampMinAlpha(p.descBot, 0xC8u);
            p.tabTop = themeIniClampMinAlpha(p.tabTop, 0xC8u);
            p.tabBot = themeIniClampMinAlpha(p.tabBot, 0xC8u);
            p.activeTabText = themeIniClampMinAlpha(p.activeTabText, 0xD0u);
            p.tabInactiveText = themeIniClampMinAlpha(p.tabInactiveText, 0xD0u);
            p.mutedText = themeIniClampMinAlpha(p.mutedText, 0xD0u);
            p.descText = themeIniClampMinAlpha(p.descText, 0xD0u);
            p.divider = themeIniClampMinAlpha(p.divider, 0x80u);
            p.bevelLight = themeIniClampMinAlpha(p.bevelLight, 0x80u);
            p.bevelDark = themeIniClampMinAlpha(p.bevelDark, 0x80u);
        }
        return out.keysApplied > 0u;
    }
}
}
