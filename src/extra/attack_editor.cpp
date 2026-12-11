#include "extra/attack_editor.h"

#include <OS/OSCache.h>
#include <ft/ft_common_data_accesser.h>
#include <string.h>

#include "extra/net_alloc.h"
#include "shared/game/mem.h"
#include "shared/log.h"

namespace tm {
namespace extra {
    struct AttackEditorNet {
        AttackEditorCore core;
        int boundFtKind;
        const void* boundFtData;
        const u32* boundSubMain;
        const u32* boundSubFlags;
        u16 subactionCount;
        u16 pad;
        char diffBuf[kAtkDiffBufBytes];
    };

#ifdef __MWERKS__
    static AttackEditorNet* s_net = NULL;
#else
    static AttackEditorNet s_hostNet;
    static AttackEditorNet* s_net = NULL;
#endif

    static void flushArg(void* addr, u32 bytes)
    {
        if (addr != NULL && bytes > 0u)
        {
            DCFlushRange(addr, bytes);
        }
    }

    static bool validPtr(const void* ptr)
    {
        return game::isRam(ptr);
    }

    static bool pacResident(const AttackEditorNet& net)
    {
        if (net.boundFtKind < 0 || net.boundFtData == NULL || net.boundSubMain == NULL)
        {
            return false;
        }
        const void* live = extraFtCommonData(net.boundFtKind);
        if (live != net.boundFtData || !game::isRam(live))
        {
            return false;
        }
        return game::wordAt(live, 0x30u) == reinterpret_cast<u32>(net.boundSubMain);
    }

    static void clearBinding(AttackEditorNet& net)
    {
        atkCoreReset(net.core);
        net.boundFtKind = -1;
        net.boundFtData = NULL;
        net.boundSubMain = NULL;
        net.boundSubFlags = NULL;
        net.subactionCount = 0u;
    }

    static const char* subNameLookup(void* ctx, u16 subId)
    {
        const AttackEditorNet* net = static_cast<const AttackEditorNet*>(ctx);
        if (net == NULL || !pacResident(*net) || net->boundSubFlags == NULL || subId >= net->subactionCount)
        {
            return NULL;
        }
        // ftData+0x00 subactionFlags: 8 bytes/entry (+0x00 flags, +0x04 const char* name).
        const u32* entry = net->boundSubFlags + static_cast<u32>(subId) * 2u;
        if (!game::isRamWord(entry, 4u))
        {
            return NULL;
        }
        const char* name = reinterpret_cast<const char*>(entry[1]);
        return game::isRam(name) ? name : NULL;
    }

    void attackEditorAttach()
    {
#ifdef __MWERKS__
        freeNetSlot(reinterpret_cast<void**>(&s_net));
        s_net = static_cast<AttackEditorNet*>(allocNetZero(static_cast<u32>(sizeof(AttackEditorNet))));
#else
        memset(&s_hostNet, 0, sizeof(s_hostNet));
        s_net = &s_hostNet;
#endif
        if (s_net != NULL)
        {
            clearBinding(*s_net);
        }
    }

    void attackEditorPrepareSwap()
    {
        if (s_net == NULL)
        {
            return;
        }
        if (pacResident(*s_net) && s_net->core.patchCount > 0u)
        {
            int n = atkResetAll(s_net->core, flushArg);
            TM_LOG("atkedit: restored %d arg(s) before swap\n", n);
        }
        clearBinding(*s_net);
    }

    void attackEditorDetach()
    {
        attackEditorPrepareSwap();
#ifdef __MWERKS__
        freeNetSlot(reinterpret_cast<void**>(&s_net));
#else
        s_net = NULL;
#endif
    }

    bool attackEditorBindFighter(int kind, int motionNumHint)
    {
        if (s_net == NULL || kind < 0 || kind >= 128)
        {
            return false;
        }
        if (s_net->boundFtKind != -1 && (s_net->boundFtKind != kind || !pacResident(*s_net)))
        {
            attackEditorPrepareSwap();
        }
        const void* ftData = extraFtCommonData(kind);
        if (!game::isRam(ftData))
        {
            return false;
        }
        u32 subMainAddr = game::wordAt(ftData, 0x30u);
        u32 subGfxAddr = game::wordAt(ftData, 0x34u);
        u32 subFlagsAddr = game::wordAt(ftData, 0x00u);
        if (!game::isRam(reinterpret_cast<const void*>(subMainAddr)) || (subMainAddr & 3u) != 0u)
        {
            return false;
        }
        u32 count = 0u;
        if (subGfxAddr > subMainAddr && (subGfxAddr - subMainAddr) <= static_cast<u32>(kAtkMaxSubactions) * 4u)
        {
            count = (subGfxAddr - subMainAddr) / 4u;
        }
        if (motionNumHint > 0)
        {
            u32 mh = static_cast<u32>(motionNumHint);
            if (count == 0u || mh < count)
            {
                count = mh;
            }
        }
        if (count == 0u)
        {
            return false;
        }
        if (count > kAtkMaxSubactions)
        {
            count = kAtkMaxSubactions;
        }
        s_net->boundFtKind = kind;
        s_net->boundFtData = ftData;
        s_net->boundSubMain = reinterpret_cast<const u32*>(subMainAddr);
        s_net->boundSubFlags = (game::isRam(reinterpret_cast<const void*>(subFlagsAddr)) && (subFlagsAddr & 3u) == 0u)
                                   ? reinterpret_cast<const u32*>(subFlagsAddr)
                                   : NULL;
        s_net->subactionCount = static_cast<u16>(count);
        return true;
    }

    int attackEditorBoundFighter()
    {
        return (s_net != NULL && pacResident(*s_net)) ? s_net->boundFtKind : -1;
    }

    u16 attackEditorSubactionCount()
    {
        return (s_net != NULL && pacResident(*s_net)) ? s_net->subactionCount : 0u;
    }

    const char* attackEditorSubactionName(u16 subId)
    {
        return s_net != NULL ? subNameLookup(s_net, subId) : NULL;
    }

    int attackEditorScanSubaction(u16 subId, HitboxRef* out, int maxOut)
    {
        if (s_net == NULL || !pacResident(*s_net) || subId >= s_net->subactionCount)
        {
            return 0;
        }
        PsaRawCmd* start = reinterpret_cast<PsaRawCmd*>(s_net->boundSubMain[subId]);
        return atkScanSubaction(start, subId, out, maxOut, validPtr);
    }

    static bool validHitboxRef(const HitboxRef& ref)
    {
        u32 argCount = ref.isSpecial ? 15u : 13u;
        return game::isRamWord(ref.cmd, 4u)
               && game::isRamSpan(reinterpret_cast<u32>(ref.cmd->args), argCount * sizeof(PsaRawArg));
    }

    bool attackEditorDecodeHitbox(const HitboxRef& ref, HitboxStats& out)
    {
        if (s_net == NULL || !pacResident(*s_net) || !validHitboxRef(ref))
        {
            return false;
        }
        return atkDecodeHitbox(ref.cmd, out);
    }

    AtkResult attackEditorPatchInt(const HitboxRef& ref, AtkField field, s32 value, bool allowOverrideVar)
    {
        if (s_net == NULL || s_net->boundFtKind < 0)
        {
            return kAtkErrNotBound;
        }
        if (!pacResident(*s_net))
        {
            clearBinding(*s_net);
            return kAtkErrNotResident;
        }
        if (!validHitboxRef(ref))
        {
            return kAtkErrInvalidArg;
        }
        return atkPatchFieldInt(s_net->core, ref.cmd, ref.subId, ref.cmdIdx, field, value, allowOverrideVar, flushArg);
    }

    AtkResult attackEditorPatchFloat(const HitboxRef& ref, AtkField field, float value, bool allowOverrideVar)
    {
        if (s_net == NULL || s_net->boundFtKind < 0)
        {
            return kAtkErrNotBound;
        }
        if (!pacResident(*s_net))
        {
            clearBinding(*s_net);
            return kAtkErrNotResident;
        }
        if (!validHitboxRef(ref))
        {
            return kAtkErrInvalidArg;
        }
        return atkPatchFieldFloat(s_net->core, ref.cmd, ref.subId, ref.cmdIdx, field, value, allowOverrideVar,
                                  flushArg);
    }

    bool attackEditorUndo()
    {
        if (s_net == NULL || !pacResident(*s_net))
        {
            return false;
        }
        return atkUndo(s_net->core, flushArg);
    }

    bool attackEditorRedo()
    {
        if (s_net == NULL || !pacResident(*s_net))
        {
            return false;
        }
        return atkRedo(s_net->core, flushArg);
    }

    int attackEditorResetMove(u16 subId)
    {
        if (s_net == NULL || !pacResident(*s_net))
        {
            return 0;
        }
        return atkResetMove(s_net->core, subId, flushArg);
    }

    int attackEditorResetAll()
    {
        if (s_net == NULL)
        {
            return 0;
        }
        if (!pacResident(*s_net))
        {
            clearBinding(*s_net);
            return 0;
        }
        return atkResetAll(s_net->core, flushArg);
    }

    u16 attackEditorDirtyCount()
    {
        return (s_net != NULL && pacResident(*s_net)) ? atkDirtyCount(s_net->core) : 0u;
    }

    u16 attackEditorMoveDirtyCount(u16 subId)
    {
        if (s_net == NULL || !pacResident(*s_net))
        {
            return 0u;
        }
        u16 n = 0u;
        for (u16 i = 0u; i < s_net->core.patchCount; i++)
        {
            const PatchEntry& pe = s_net->core.patches[i];
            if (pe.subId == subId && pe.addr != NULL
                && (pe.addr[0] != pe.origType || pe.addr[1] != pe.origData))
            {
                n++;
            }
        }
        return n;
    }

    bool attackEditorFieldDirty(const HitboxRef& ref, AtkField field)
    {
        if (s_net == NULL || !pacResident(*s_net) || !validHitboxRef(ref))
        {
            return false;
        }
        u8 argIdx = atkFieldArgIdx(field);
        u8 maxArgs = ref.isSpecial ? 15u : 13u;
        if (argIdx >= maxArgs)
        {
            return false;
        }
        const PsaRawArg* arg = &ref.cmd->args[argIdx];
        int idx = atkFindPatch(s_net->core, reinterpret_cast<const u32*>(arg));
        if (idx < 0)
        {
            return false;
        }
        const PatchEntry& pe = s_net->core.patches[idx];
        if (arg->argType != pe.origType)
        {
            return true;
        }
        u32 cur = arg->data;
        u32 orig = pe.origData;
        switch (field)
        {
        case kFieldBone:         return (cur >> 16) != (orig >> 16);
        case kFieldGroup:        return ((cur >> 8) & 0xFFu) != ((orig >> 8) & 0xFFu);
        case kFieldId:           return (cur & 0xFFu) != (orig & 0xFFu);
        case kFieldWbkb:         return (cur >> 16) != (orig >> 16);
        case kFieldKbg:          return (cur & 0xFFFFu) != (orig & 0xFFFFu);
        case kFieldShieldDmg:    return (cur >> 16) != (orig >> 16);
        case kFieldBkb:          return (cur & 0xFFFFu) != (orig & 0xFFFFu);
        case kFieldFlags:        return (cur & kAtkFlagRebound) != (orig & kAtkFlagRebound);
        case kFieldSpecialFlags: return (cur & kAtkSpecFlagFrontOnly) != (orig & kAtkSpecFlagFrontOnly);
        default:                 return cur != orig;
        }
    }

    int attackEditorFormatDiff(const char* fighterName, char* out, int outSize)
    {
        if (s_net == NULL || !pacResident(*s_net))
        {
            if (out != NULL && outSize > 0)
            {
                out[0] = '\0';
            }
            return 0;
        }
        return atkFormatDiff(s_net->core, fighterName, subNameLookup, s_net, out, outSize);
    }

    void attackEditorLogDiff(const char* fighterName)
    {
        if (s_net == NULL || !pacResident(*s_net) || s_net->core.patchCount == 0u)
        {
            return;
        }
        int len = atkFormatDiff(s_net->core, fighterName, subNameLookup, s_net, s_net->diffBuf,
                                static_cast<int>(sizeof(s_net->diffBuf)));
        if (len <= 0)
        {
            return;
        }
        char* p = s_net->diffBuf;
        while (*p != '\0')
        {
            char* nl = p;
            while (*nl != '\0' && *nl != '\n')
            {
                nl++;
            }
            if (*nl == '\n')
            {
                *nl = '\0';
            }
            else
            {
                nl = NULL;
            }
            if (*p != '\0')
            {
                TM_LOG("%s\n", p);
            }
            if (nl == NULL)
            {
                break;
            }
            p = nl + 1;
        }
    }
}
}
