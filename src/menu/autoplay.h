// Auto-play: a launcher (Brawl Online's "Practice in Training") writes the
// SD path of one replay into kAutoplayFile before it boots the game. The boot
// menu then opens Replays at once, and the Vault plays that replay from the
// SD Replays list, with Takeover as the player set it. The Vault empties the
// file as it takes the request, so it plays once; an empty or missing file
// is no request.
#pragma once

#include <revolution/FA.h>
#include <string.h>
#include <types.h>

namespace tm {
namespace menu {
namespace autoplay {
    static const char kAutoplayFile[] = "/Project+/replays/autoplay.txt";
    static const u32 kAutoplayPathCap = 128u;

    // A launcher's list: with this file on the card, the launcher keeps its
    // player's replays in /Project+/replays/, and Replays is that list alone.
    // It opens at once, newest first, with the players' names and when each
    // was recorded; Brawl's own Vault list (every game's replays in the shared
    // save) is not offered, and Back leaves the Vault.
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
        for (u32 i = 0; i < 5u; i++)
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

    // The requested replay's SD path into `out` (kAutoplayPathCap bytes): an
    // absolute path to a .brep (the Vault plays it only when its SD Replays
    // list has it). False when there is no request.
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

    // Takes the request: the file is left empty.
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
