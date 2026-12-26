// Launcher auto-play & replay-list marker helpers (Brawl Online integration).
// When /Project+/replays/autoplay.txt holds a .brep path, Boot Mode Select opens
// Replays immediately and the Vault launches that replay once (emptying the file).
// When /Project+/replays/brawlonline.txt is present, Replays opens directly into
// the launcher's /Project+/replays list with player names and recording dates.
#pragma once

#include <revolution/FA.h>
#include <string.h>
#include <types.h>

namespace tm {
namespace menu {
namespace autoplay {
    static const char kAutoplayFile[] = "/Project+/replays/autoplay.txt";
    static const u32 kAutoplayPathCap = 128u;
    static const char kListMarkerFile[] = "/Project+/replays/brawlonline.txt";

    inline bool listMode()
    {
        FAHandle* fh = FAFopen(kListMarkerFile, "rb");
        if (fh == NULL)
        {
            return false;
        }
        FAFclose(fh);
        return true;
    }

    static const char kBrepExt[] = ".brep";

    inline bool endsWithBrepCi(const char* s, u32 n)
    {
        if (n < 6u)
        {
            return false;
        }
        for (u32 i = 0u; i < 5u; i++)
        {
            char c = s[n - 5u + i];
            if (c >= 'A' && c <= 'Z')
            {
                c = static_cast<char>(c - 'A' + 'a');
            }
            if (c != kBrepExt[i])
            {
                return false;
            }
        }
        return true;
    }

    inline bool read(char* out)
    {
        out[0] = '\0';
        FAHandle* fh = FAFopen(kAutoplayFile, "rb");
        if (fh == NULL)
        {
            return false;
        }
        int got = FAFread(out, 1, kAutoplayPathCap - 1u, fh);
        FAFclose(fh);
        u32 n = got > 0 ? static_cast<u32>(got) : 0u;
        out[n] = '\0';
        while (n > 0u && (out[n - 1u] == '\n' || out[n - 1u] == '\r' || out[n - 1u] == ' '))
        {
            out[--n] = '\0';
        }
        if (n == 0u || out[0] != '/' || !endsWithBrepCi(out, n))
        {
            out[0] = '\0';
            return false;
        }
        return true;
    }

    inline void clear()
    {
        FAHandle* fh = FAFopen(kAutoplayFile, "wb");
        if (fh != NULL)
        {
            FAFclose(fh);
        }
    }

    inline bool samePathCi(const char* a, const char* b)
    {
        for (;; a++, b++)
        {
            char x = *a, y = *b;
            if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
            if (x != y) return false;
            if (x == '\0') return true;
        }
    }
}
}
}
