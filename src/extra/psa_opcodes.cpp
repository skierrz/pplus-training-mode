// PSA AnimCmd module prefixes and opcode names adapted from fudgepop01's
// Brawl/P+ AnimCmd specification (used with permission; see CREDITS.md).
// Compressed data tables are generated into build/gen/psa_opcodes_data.inc by
// scripts/gen_psa_opcodes.py.
#include "extra/psa_opcodes.h"

#include <cstdio>

#include "extra/lz77_ascii.h"
#ifdef __MWERKS__
#include "extra/net_alloc.h"
#endif

namespace tm {
namespace extra {
#include "psa_opcodes_data.inc"

    struct PsaOpcodeNet {
        u8 spans[kPsaSpanBytes];
        u8 codes[kPsaOpCount];
        char text[kPsaStrBytes];
        u16 offsets[kPsaStrCount];
    };

#ifdef __MWERKS__
    static PsaOpcodeNet* s_net = NULL;
#else
    static PsaOpcodeNet s_hostNet;
    static PsaOpcodeNet* s_net = NULL;
#endif

    static bool populate(PsaOpcodeNet* net)
    {
        if (net == NULL)
        {
            return false;
        }
        return decompressHuffLzss(kPsaBlobComp, reinterpret_cast<char*>(net->spans), kPsaRawBytes)
               && indexPackedStrings(net->text, kPsaStrBytes, net->offsets, kPsaStrCount);
    }

    void psaOpcodesAttach()
    {
#ifdef __MWERKS__
        freeNetPtr(s_net);
        s_net = allocNetArray<PsaOpcodeNet>(1);
        if (!populate(s_net))
        {
            freeNetPtr(s_net);
        }
#else
        if (s_net == NULL && populate(&s_hostNet))
        {
            s_net = &s_hostNet;
        }
#endif
    }

    void psaOpcodesDetach()
    {
#ifdef __MWERKS__
        freeNetPtr(s_net);
#else
        s_net = NULL;
#endif
    }

    static const PsaOpcodeNet* table()
    {
#ifndef __MWERKS__
        if (s_net == NULL)
        {
            psaOpcodesAttach();
        }
#endif
        return s_net;
    }

    const char* psaModulePrefix(u8 mod)
    {
        const PsaOpcodeNet* net = table();
        if (net == NULL)
        {
            return NULL;
        }
        if (mod < kPsaLowMods)
        {
            return net->text + net->offsets[mod];
        }
        for (int i = 0; i < kPsaHiMods; i++)
        {
            if (kHiMods[i] == mod)
            {
                return net->text + net->offsets[kPsaLowMods + i];
            }
        }
        return NULL;
    }

    const char* psaOpcodeName(u32 cmdHeader)
    {
        const PsaOpcodeNet* net = table();
        if (net == NULL)
        {
            return NULL;
        }
        u8 mod = static_cast<u8>((cmdHeader >> 24) & 0xFFu);
        u8 code = static_cast<u8>((cmdHeader >> 16) & 0xFFu);
        if (mod == 0u && code == 2u && ((cmdHeader >> 8) & 0xFFu) == 0u)
        {
            return "NoEvent";
        }
        int start = 0;
        for (int s = 0; s < kPsaSpanCount; s++)
        {
            int cnt = net->spans[s * 2 + 1];
            if (net->spans[s * 2] == mod)
            {
                for (int i = 0; i < cnt; i++)
                {
                    if (net->codes[start + i] == code)
                    {
                        return net->text + net->offsets[kPsaModCount + start + i];
                    }
                }
                return NULL;
            }
            start += cnt;
        }
        return NULL;
    }

    void psaFormatOpcodeName(u32 cmdHeader, char* out, int outSize)
    {
        if (outSize <= 0)
        {
            return;
        }
        size_t cap = static_cast<size_t>(outSize);
        const char* name = cmdHeader == 0u ? "-" : psaOpcodeName(cmdHeader);
        if (name != NULL)
        {
            snprintf(out, cap, "%s", name);
            return;
        }
        u8 mod = static_cast<u8>((cmdHeader >> 24) & 0xFFu);
        unsigned code = static_cast<unsigned>((cmdHeader >> 16) & 0xFFu);
        const char* prefix = psaModulePrefix(mod);
        if (prefix != NULL)
        {
            snprintf(out, cap, "%s:%02X", prefix, code);
        }
        else
        {
            snprintf(out, cap, "%02X:%02X", static_cast<unsigned>(mod), code);
        }
    }

    void psaFormatArg(u32 type, u32 content, char* out, int outSize)
    {
        if (outSize <= 0)
        {
            return;
        }
        size_t cap = static_cast<size_t>(outSize);
        unsigned u = static_cast<unsigned>(content);
        const char* fmt = NULL;
        switch (type)
        {
        case 0u: // int
            fmt = "%d";
            break;
        case 1u: // scalar (fixed-point / 60000; ac_anim_cmd_impl.h:46)
        {
            s32 raw = static_cast<s32>(content);
            bool neg = raw < 0;
            u32 mag = neg ? (static_cast<u32>(-(raw + 1)) + 1u) : static_cast<u32>(raw);
            u32 cents = (mag + 300u) / 600u;
            const char* sign = (neg && cents != 0u) ? "-" : "";
            unsigned whole = static_cast<unsigned>(cents / 100u);
            unsigned frac = static_cast<unsigned>(cents % 100u);
            snprintf(out, cap, frac == 0u ? "%s%u" : "%s%u.%02u", sign, whole, frac);
            return;
        }
        case 2u: // offset / relocated pointer
            fmt = "@%X";
            break;
        case 3u: // bool
            fmt = content != 0u ? "true" : "false";
            break;
        case 4u: // file
            fmt = "f:%X";
            break;
        case 5u: // variable (IC/LA/RA + Basic/Float/Bit + index; so_anim_cmd.h:9-17)
        {
            static const char kMem[] = "IC\0LA\0RA";
            static const char kKind[] = "Int\0Flt\0Bit";
            u32 mem = (content >> 28) & 0xFu;
            u32 kind = (content >> 24) & 0xFu;
            if (mem < 3u && kind < 3u)
            {
                snprintf(out, cap, "%s-%s[%u]", kMem + mem * 3u, kKind + kind * 4u,
                         static_cast<unsigned>(content & 0x00FFFFFFu));
                return;
            }
            fmt = "V:%X";
            break;
        }
        case 6u: // requirement (bit 31 = inverted)
            snprintf(out, cap, "%sR:%X", (content & 0x80000000u) != 0u ? "!" : "",
                     static_cast<unsigned>(content & 0x7FFFFFFFu));
            return;
        default:
            snprintf(out, cap, "?%u:%X", static_cast<unsigned>(type), u);
            return;
        }
        snprintf(out, cap, fmt, u);
    }
}
}
