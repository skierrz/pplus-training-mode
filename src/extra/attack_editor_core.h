#pragma once

#include <cstdio>
#include <string.h>
#include <types.h>

#include "extra/psa_opcodes.h"
#include "shared/interface.h"
#include "shared/version.h"

// Pure C++03 core for Ripple's In-Game Attack Stat Editor (MEM2 PSA hitbox
// decoding, bitfield packing, fixed-point 60000 scalar rounding, VAR-arg
// protection, bounded subroutine scanner, 128-slot factory-baseline undo/redo,
// and [ATKDIFF] text formatting). Zero Brawl headers so PC host tests run the
// exact code linked into TrainingModeExtra.rel.
namespace tm {
namespace extra {
    enum {
        kAtkCmdMask = 0xFFFFFF00u,
        kAtkCmdHitbox13 = 0x06000D00u,   // Offensive Collision (13 args: 0..12)
        kAtkCmdHitbox15 = 0x06150F00u,   // Special Offensive Collision (15 args: 0..14)
        kAtkCmdEnd = 0x00000000u,
        kAtkCmdCall = 0x00070100u,       // Subroutine Call (arg0 = ptr)
        kAtkCmdReturn = 0x00080000u,
        kAtkCmdGoto = 0x00090100u,       // Goto (arg0 = ptr)

        kAtkArgInt = 0u,
        kAtkArgScalar = 1u,
        kAtkArgPtr = 2u,
        kAtkArgVar = 5u,
        kAtkScalarScale = 60000,

        // P+ 3.2.1 hitbox flags:
        kAtkFlagRebound = 0x10000000u,       // arg[12]: P+ m_rebound
        kAtkSpecFlagFrontOnly = 0x00200000u, // arg[14]: P+ m_targetLr Front-Only

        kAtkMaxPatches = 128,
        kAtkMaxHistory = 128,
        kAtkMaxSubHitboxes = 32,
        kAtkScanMaxCmds = 256,
        kAtkScanMaxDepth = 4,
        kAtkScanMaxVisited = 16,
        kAtkMaxSubactions = 1024,
        kAtkDiffBufBytes = 2048
    };

    enum AtkResult {
        kAtkOk = 0,
        kAtkErrNotBound = 1,
        kAtkErrInvalidArg = 2,
        kAtkErrVarArg = 3,
        kAtkErrTableFull = 4,
        kAtkErrNoChange = 5,
        kAtkErrNotSpecial = 6,
        kAtkErrNotResident = 7
    };

    enum AtkField {
        kFieldBone = 0,
        kFieldGroup,
        kFieldId,
        kFieldDamage,
        kFieldAngle,
        kFieldKbg,
        kFieldWbkb,
        kFieldBkb,
        kFieldShieldDmg,
        kFieldSize,
        kFieldOffX,
        kFieldOffY,
        kFieldOffZ,
        kFieldTrip,
        kFieldHitlag,
        kFieldSdi,
        kFieldFlags,
        kFieldRehit,
        kFieldSpecialFlags,
        kFieldCount
    };

    // Binary-exact 8-byte mirrors of acCmdArgConv & acAnimCmdConv.
    struct PsaRawArg {
        u32 argType; // +0x00
        u32 data;    // +0x04
    };
    struct PsaRawCmd {
        u32 header;      // +0x00: (group<<24)|(type<<16)|(argc<<8)|option
        PsaRawArg* args; // +0x04: relocated pointer to PsaRawArg[argc]
    };
    TM_STATIC_ASSERT(sizeof(PsaRawArg) == 8, tm_atk_raw_arg_size);
    TM_STATIC_ASSERT(sizeof(PsaRawCmd) == 8, tm_atk_raw_cmd_size);

    struct HitboxStats {
        u8 isSpecial;      // 0 = 0x06000D00 (13 args), 1 = 0x06150F00 (15 args)
        u8 id;             // arg[0] bits 0..7
        u8 group;          // arg[0] bits 8..15
        u8 pad0;
        u16 bone;          // arg[0] bits 16..31
        u16 varMask;       // bit i set if arg[i].argType == 5 (VAR)
        u16 nonLitMask;    // bit i set if arg[i].argType != expected literal type
        s16 shieldDmg;     // arg[4] bits 16..31
        u16 kbg;           // arg[3] bits 0..15
        u16 wbkb;          // arg[3] bits 16..31
        u16 bkb;           // arg[4] bits 0..15
        u16 rehitRate;     // arg[13] low 16b (0 if !isSpecial)
        s32 damage;        // arg[1]
        s32 angle;         // arg[2]
        float size;        // arg[5] scalar / 60000.0f
        float offsetX;     // arg[6] scalar / 60000.0f
        float offsetY;     // arg[7] scalar / 60000.0f
        float offsetZ;     // arg[8] scalar / 60000.0f
        float tripChance;  // arg[9] scalar / 60000.0f
        float hitlagMult;  // arg[10] scalar / 60000.0f
        float sdiMult;     // arg[11] scalar / 60000.0f
        u32 flags;         // arg[12] raw 32-bit flags
        u32 specialFlags;  // arg[14] raw 32-bit special flags (0 if !isSpecial)
    };

    struct HitboxRef {
        PsaRawCmd* cmd;    // pointer to acAnimCmdConv in MEM2
        u16 subId;         // subaction index
        u8 cmdIdx;         // 0-based hitbox ordinal within this subaction
        u8 isSpecial;      // 1 if 0x06150F00, 0 if 0x06000D00
        u8 id;             // decoded arg[0] & 0xFF
        u8 inSubroutine;   // 1 if reached via Call / Goto
        u8 pad[2];
    };

    // 16-byte factory baseline record (128 * 16 = 2048 B).
    struct PatchEntry {
        u32* addr;     // +0x00: PsaRawArg* cast to u32* (addr[0]=argType, addr[1]=data)
        u32 origType;  // +0x04
        u32 origData;  // +0x08
        u16 subId;     // +0x0C
        u8 cmdIdx;     // +0x0E
        u8 argIdx;     // +0x0F
    };
    TM_STATIC_ASSERT(sizeof(PatchEntry) == 16, tm_atk_patch_entry_size);

    // 24-byte multi-step Undo / Redo record (128 * 24 = 3072 B).
    struct UndoStep {
        u32* addr;     // +0x00
        u32 prevType;  // +0x04
        u32 prevData;  // +0x08
        u32 nextType;  // +0x0C
        u32 nextData;  // +0x10
        u16 subId;     // +0x14
        u8 cmdIdx;     // +0x16
        u8 argIdx;     // +0x17
    };
    TM_STATIC_ASSERT(sizeof(UndoStep) == 24, tm_atk_undo_step_size);

    struct AttackEditorCore {
        PatchEntry patches[kAtkMaxPatches];
        UndoStep history[kAtkMaxHistory];
        u16 patchCount;
        u16 historyCursor;
        u16 historyLen;
        u16 pad;
    };

    typedef void (*AtkFlushFn)(void* addr, u32 bytes);
    typedef bool (*AtkValidPtrFn)(const void* ptr);
    typedef const char* (*AtkSubNameFn)(void* ctx, u16 subId);

    inline void atkCoreReset(AttackEditorCore& core)
    {
        memset(&core, 0, sizeof(core));
    }

    inline u32 atkExpectedArgType(u8 argIdx)
    {
        return (argIdx >= 5u && argIdx <= 11u) ? static_cast<u32>(kAtkArgScalar) : static_cast<u32>(kAtkArgInt);
    }

    inline bool atkIsHitboxCmd(u32 hdr, bool& outSpecial)
    {
        u32 op = hdr & kAtkCmdMask;
        if (op == kAtkCmdHitbox13)
        {
            outSpecial = false;
            return true;
        }
        if (op == kAtkCmdHitbox15)
        {
            outSpecial = true;
            return true;
        }
        return false;
    }

    inline float atkScalarToFloat(s32 raw)
    {
        return static_cast<float>(raw) / 60000.0f;
    }

    inline s32 atkFloatToScalar(float v)
    {
        if (!(v == v))
        {
            return 0;
        }
        if (v > 35000.0f)
        {
            v = 35000.0f;
        }
        else if (v < -35000.0f)
        {
            v = -35000.0f;
        }
        double s = static_cast<double>(v) * 60000.0;
        return static_cast<s32>(s >= 0.0 ? (s + 0.5) : (s - 0.5));
    }

    inline u32 atkPackArg0(u16 bone, u8 group, u8 id)
    {
        return (static_cast<u32>(bone) << 16) | (static_cast<u32>(group) << 8) | static_cast<u32>(id);
    }

    inline u32 atkPackArg3(u16 wbkb, u16 kbg)
    {
        return (static_cast<u32>(wbkb) << 16) | static_cast<u32>(kbg);
    }

    inline u32 atkPackArg4(s16 shieldDmg, u16 bkb)
    {
        return (static_cast<u32>(static_cast<u16>(shieldDmg)) << 16) | static_cast<u32>(bkb);
    }

    inline u32 atkSetFlagBit(u32 flags, u32 mask, bool on)
    {
        return on ? (flags | mask) : (flags & ~mask);
    }

    static inline u8 atkFieldArgIdx(AtkField field)
    {
        static const u8 kMap[kFieldCount] = {
            0,  // kFieldBone
            0,  // kFieldGroup
            0,  // kFieldId
            1,  // kFieldDamage
            2,  // kFieldAngle
            3,  // kFieldKbg
            3,  // kFieldWbkb
            4,  // kFieldBkb
            4,  // kFieldShieldDmg
            5,  // kFieldSize
            6,  // kFieldOffX
            7,  // kFieldOffY
            8,  // kFieldOffZ
            9,  // kFieldTrip
            10, // kFieldHitlag
            11, // kFieldSdi
            12, // kFieldFlags
            13, // kFieldRehit
            14  // kFieldSpecialFlags
        };
        return (field >= 0 && field < kFieldCount) ? kMap[field] : 255u;
    }

    inline void atkWriteRaw(u32* addr, u32 argType, u32 data, AtkFlushFn flushFn)
    {
        addr[0] = argType;
        addr[1] = data;
        if (flushFn != NULL)
        {
            flushFn(addr, sizeof(PsaRawArg));
        }
    }

    inline int atkFindPatch(const AttackEditorCore& core, const u32* addr)
    {
        for (u16 i = 0; i < core.patchCount; i++)
        {
            if (core.patches[i].addr == addr)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    inline void atkRemovePatchAt(AttackEditorCore& core, int idx)
    {
        if (idx < 0 || idx >= static_cast<int>(core.patchCount))
        {
            return;
        }
        for (int i = idx; i + 1 < static_cast<int>(core.patchCount); i++)
        {
            core.patches[i] = core.patches[i + 1];
        }
        core.patchCount--;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline bool atkDecodeHitbox(const PsaRawCmd* cmd, HitboxStats& out)
    {
        memset(&out, 0, sizeof(out));
        if (cmd == NULL || cmd->args == NULL)
        {
            return false;
        }
        bool isSpecial = false;
        if (!atkIsHitboxCmd(cmd->header, isSpecial))
        {
            return false;
        }
        out.isSpecial = isSpecial ? 1u : 0u;
        u8 count = isSpecial ? 15u : 13u;
        const PsaRawArg* a = cmd->args;
        for (u8 i = 0; i < count; i++)
        {
            if (a[i].argType == kAtkArgVar)
            {
                out.varMask |= static_cast<u16>(1u << i);
            }
            if (a[i].argType != atkExpectedArgType(i))
            {
                out.nonLitMask |= static_cast<u16>(1u << i);
            }
        }
        u32 d0 = a[0].data;
        out.id = static_cast<u8>(d0 & 0xFFu);
        out.group = static_cast<u8>((d0 >> 8) & 0xFFu);
        out.bone = static_cast<u16>((d0 >> 16) & 0xFFFFu);
        out.damage = static_cast<s32>(a[1].data);
        out.angle = static_cast<s32>(a[2].data);
        u32 d3 = a[3].data;
        out.kbg = static_cast<u16>(d3 & 0xFFFFu);
        out.wbkb = static_cast<u16>((d3 >> 16) & 0xFFFFu);
        u32 d4 = a[4].data;
        out.bkb = static_cast<u16>(d4 & 0xFFFFu);
        out.shieldDmg = static_cast<s16>((d4 >> 16) & 0xFFFFu);
        out.size = atkScalarToFloat(static_cast<s32>(a[5].data));
        out.offsetX = atkScalarToFloat(static_cast<s32>(a[6].data));
        out.offsetY = atkScalarToFloat(static_cast<s32>(a[7].data));
        out.offsetZ = atkScalarToFloat(static_cast<s32>(a[8].data));
        out.tripChance = atkScalarToFloat(static_cast<s32>(a[9].data));
        out.hitlagMult = atkScalarToFloat(static_cast<s32>(a[10].data));
        out.sdiMult = atkScalarToFloat(static_cast<s32>(a[11].data));
        out.flags = a[12].data;
        if (isSpecial)
        {
            out.rehitRate = static_cast<u16>(a[13].data & 0xFFFFu);
            out.specialFlags = a[14].data;
        }
        return true;
    }

    inline AtkResult atkApplyArgPatch(AttackEditorCore& core, PsaRawCmd* cmd, u16 subId, u8 cmdIdx, u8 argIdx,
                                      u32 newType, u32 newData, bool allowOverrideVar, AtkFlushFn flushFn = NULL)
    {
        if (cmd == NULL || cmd->args == NULL)
        {
            return kAtkErrInvalidArg;
        }
        bool isSpecial = false;
        if (!atkIsHitboxCmd(cmd->header, isSpecial))
        {
            return kAtkErrInvalidArg;
        }
        if (argIdx >= 15u)
        {
            return kAtkErrInvalidArg;
        }
        if (argIdx >= 13u && !isSpecial)
        {
            return kAtkErrNotSpecial;
        }
        PsaRawArg* target = &cmd->args[argIdx];
        u32 curType = target->argType;
        u32 curData = target->data;
        if (!allowOverrideVar && (curType == kAtkArgVar || curType != atkExpectedArgType(argIdx)))
        {
            return kAtkErrVarArg;
        }
        if (curType == newType && curData == newData)
        {
            return kAtkErrNoChange;
        }

        u32* rawAddr = reinterpret_cast<u32*>(target);
        if (atkFindPatch(core, rawAddr) < 0)
        {
            if (core.patchCount >= kAtkMaxPatches)
            {
                return kAtkErrTableFull;
            }
            PatchEntry& pe = core.patches[core.patchCount++];
            pe.addr = rawAddr;
            pe.origType = curType;
            pe.origData = curData;
            pe.subId = subId;
            pe.cmdIdx = cmdIdx;
            pe.argIdx = argIdx;
        }

        core.historyLen = core.historyCursor;
        if (core.historyLen >= kAtkMaxHistory)
        {
            for (int hi = 0; hi < kAtkMaxHistory - 1; hi++)
            {
                core.history[hi] = core.history[hi + 1];
            }
            core.historyLen = kAtkMaxHistory - 1;
            core.historyCursor = core.historyLen;
        }
        UndoStep& st = core.history[core.historyLen++];
        st.addr = rawAddr;
        st.prevType = curType;
        st.prevData = curData;
        st.nextType = newType;
        st.nextData = newData;
        st.subId = subId;
        st.cmdIdx = cmdIdx;
        st.argIdx = argIdx;
        core.historyCursor = core.historyLen;

        atkWriteRaw(rawAddr, newType, newData, flushFn);
        return kAtkOk;
    }

    inline AtkResult atkPatchFieldInt(AttackEditorCore& core, PsaRawCmd* cmd, u16 subId, u8 cmdIdx, AtkField field,
                                      s32 value, bool allowOverrideVar, AtkFlushFn flushFn = NULL)
    {
        u8 argIdx = atkFieldArgIdx(field);
        if (argIdx >= 15u || cmd == NULL || cmd->args == NULL)
        {
            return kAtkErrInvalidArg;
        }
        bool isSpecial = false;
        if (!atkIsHitboxCmd(cmd->header, isSpecial))
        {
            return kAtkErrInvalidArg;
        }
        if (argIdx >= 13u && !isSpecial)
        {
            return kAtkErrNotSpecial;
        }
        if (atkExpectedArgType(argIdx) != kAtkArgInt)
        {
            return kAtkErrInvalidArg;
        }
        u32 curData = cmd->args[argIdx].data;
        u32 newData = static_cast<u32>(value);
        switch (field)
        {
        case kFieldBone:
            newData = atkPackArg0(static_cast<u16>(value & 0xFFFF), static_cast<u8>((curData >> 8) & 0xFFu),
                                  static_cast<u8>(curData & 0xFFu));
            break;
        case kFieldGroup:
            newData = atkPackArg0(static_cast<u16>((curData >> 16) & 0xFFFFu), static_cast<u8>(value & 0xFF),
                                  static_cast<u8>(curData & 0xFFu));
            break;
        case kFieldId:
            newData = atkPackArg0(static_cast<u16>((curData >> 16) & 0xFFFFu), static_cast<u8>((curData >> 8) & 0xFFu),
                                  static_cast<u8>(value & 0xFF));
            break;
        case kFieldKbg:
            newData = atkPackArg3(static_cast<u16>((curData >> 16) & 0xFFFFu), static_cast<u16>(value & 0xFFFF));
            break;
        case kFieldWbkb:
            newData = atkPackArg3(static_cast<u16>(value & 0xFFFF), static_cast<u16>(curData & 0xFFFFu));
            break;
        case kFieldBkb:
            newData = atkPackArg4(static_cast<s16>((curData >> 16) & 0xFFFFu), static_cast<u16>(value & 0xFFFF));
            break;
        case kFieldShieldDmg:
            newData = atkPackArg4(static_cast<s16>(value), static_cast<u16>(curData & 0xFFFFu));
            break;
        case kFieldRehit:
            newData = (curData & 0xFFFF0000u) | static_cast<u32>(value & 0xFFFF);
            break;
        default:
            break;
        }
        return atkApplyArgPatch(core, cmd, subId, cmdIdx, argIdx, kAtkArgInt, newData, allowOverrideVar, flushFn);
    }

    inline AtkResult atkPatchFieldFloat(AttackEditorCore& core, PsaRawCmd* cmd, u16 subId, u8 cmdIdx, AtkField field,
                                        float value, bool allowOverrideVar, AtkFlushFn flushFn = NULL)
    {
        u8 argIdx = atkFieldArgIdx(field);
        if (argIdx >= 15u || atkExpectedArgType(argIdx) != kAtkArgScalar)
        {
            return kAtkErrInvalidArg;
        }
        u32 raw = static_cast<u32>(atkFloatToScalar(value));
        return atkApplyArgPatch(core, cmd, subId, cmdIdx, argIdx, kAtkArgScalar, raw, allowOverrideVar, flushFn);
    }

    inline u16 atkDirtyCount(const AttackEditorCore& core)
    {
        u16 dirty = 0u;
        for (u16 i = 0u; i < core.patchCount; i++)
        {
            const PatchEntry& pe = core.patches[i];
            if (pe.addr != NULL && (pe.addr[0] != pe.origType || pe.addr[1] != pe.origData))
            {
                dirty++;
            }
        }
        return dirty;
    }

    inline bool atkHistoryHasAddr(const AttackEditorCore& core, const u32* addr)
    {
        for (u16 i = 0u; i < core.historyLen; i++)
        {
            if (core.history[i].addr == addr)
            {
                return true;
            }
        }
        return false;
    }

    inline void atkPruneUnreferencedCleanBaselines(AttackEditorCore& core)
    {
        for (int i = static_cast<int>(core.patchCount) - 1; i >= 0; i--)
        {
            const PatchEntry& pe = core.patches[i];
            if (pe.addr != NULL && pe.addr[0] == pe.origType && pe.addr[1] == pe.origData
                && !atkHistoryHasAddr(core, pe.addr))
            {
                atkRemovePatchAt(core, i);
            }
        }
    }

    inline bool atkUndo(AttackEditorCore& core, AtkFlushFn flushFn = NULL)
    {
        if (core.historyCursor == 0u)
        {
            return false;
        }
        core.historyCursor--;
        const UndoStep& st = core.history[core.historyCursor];
        if (st.addr != NULL)
        {
            atkWriteRaw(st.addr, st.prevType, st.prevData, flushFn);
        }
        return true;
    }

    inline bool atkRedo(AttackEditorCore& core, AtkFlushFn flushFn = NULL)
    {
        if (core.historyCursor >= core.historyLen)
        {
            return false;
        }
        const UndoStep& st = core.history[core.historyCursor];
        if (st.addr != NULL)
        {
            int idx = atkFindPatch(core, st.addr);
            if (idx < 0)
            {
                atkPruneUnreferencedCleanBaselines(core);
                if (core.patchCount >= kAtkMaxPatches)
                {
                    return false;
                }
                PatchEntry& pe = core.patches[core.patchCount++];
                pe.addr = st.addr;
                pe.origType = st.prevType;
                pe.origData = st.prevData;
                pe.subId = st.subId;
                pe.cmdIdx = st.cmdIdx;
                pe.argIdx = st.argIdx;
            }
            atkWriteRaw(st.addr, st.nextType, st.nextData, flushFn);
        }
        core.historyCursor++;
        return true;
    }

    inline bool atkAddrInHitboxRefs(const u32* addr, const HitboxRef* refs, int refCount)
    {
        if (addr == NULL || refs == NULL || refCount <= 0)
        {
            return false;
        }
        for (int i = 0; i < refCount; i++)
        {
            const PsaRawCmd* cmd = refs[i].cmd;
            if (cmd == NULL || cmd->args == NULL)
            {
                continue;
            }
            u8 argc = refs[i].isSpecial != 0u ? 15u : 13u;
            for (u8 a = 0u; a < argc; a++)
            {
                if (addr == reinterpret_cast<const u32*>(&cmd->args[a]))
                {
                    return true;
                }
            }
        }
        return false;
    }

    inline bool atkHistoryHasSubAddr(const AttackEditorCore& core, u16 subId, const u32* addr)
    {
        for (u16 i = 0u; i < core.historyLen; i++)
        {
            if (core.history[i].subId == subId && core.history[i].addr == addr)
            {
                return true;
            }
        }
        return false;
    }

    inline u16 atkMoveDirtyCount(const AttackEditorCore& core, u16 subId,
                                 const HitboxRef* refs = NULL, int refCount = 0)
    {
        u16 n = 0u;
        for (u16 i = 0u; i < core.patchCount; i++)
        {
            const PatchEntry& pe = core.patches[i];
            if (pe.addr == NULL || (pe.addr[0] == pe.origType && pe.addr[1] == pe.origData))
            {
                continue;
            }
            if (pe.subId == subId || atkAddrInHitboxRefs(pe.addr, refs, refCount)
                || atkHistoryHasSubAddr(core, subId, pe.addr))
            {
                n++;
            }
        }
        return n;
    }

    inline int atkResetMove(AttackEditorCore& core, u16 subId, AtkFlushFn flushFn = NULL,
                            const HitboxRef* refs = NULL, int refCount = 0)
    {
        int restored = 0;
        for (int i = static_cast<int>(core.patchCount) - 1; i >= 0; i--)
        {
            const PatchEntry& pe = core.patches[i];
            if (pe.subId == subId || atkAddrInHitboxRefs(pe.addr, refs, refCount)
                || atkHistoryHasSubAddr(core, subId, pe.addr))
            {
                if (pe.addr != NULL)
                {
                    atkWriteRaw(pe.addr, pe.origType, pe.origData, flushFn);
                }
                atkRemovePatchAt(core, i);
                restored++;
            }
        }
        u16 newLen = 0u;
        u16 newCursor = core.historyCursor;
        for (u16 i = 0u; i < core.historyLen; i++)
        {
            const UndoStep& st = core.history[i];
            // Drop every step for `subId` AND any step whose baseline was just
            // restored & removed (e.g. a shared subroutine hitbox edited via
            // another subaction) so Undo/Redo never orphans a live MEM2 patch.
            if (st.subId == subId || (st.addr != NULL && atkFindPatch(core, st.addr) < 0))
            {
                if (i < core.historyCursor && newCursor > 0u)
                {
                    newCursor--;
                }
                continue;
            }
            if (newLen != i)
            {
                core.history[newLen] = core.history[i];
            }
            newLen++;
        }
        core.historyLen = newLen;
        core.historyCursor = newCursor > newLen ? newLen : newCursor;
        return restored;
    }

    inline int atkResetAll(AttackEditorCore& core, AtkFlushFn flushFn = NULL)
    {
        int restored = static_cast<int>(core.patchCount);
        for (int i = restored - 1; i >= 0; i--)
        {
            if (core.patches[i].addr != NULL)
            {
                atkWriteRaw(core.patches[i].addr, core.patches[i].origType, core.patches[i].origData, flushFn);
            }
        }
        core.patchCount = 0u;
        core.historyCursor = 0u;
        core.historyLen = 0u;
        return restored;
    }

    // Bounded subaction stream scanner following Call (0x00070100) and Goto (0x00090100)
    // up to depth 4, max 256 cmds, with 16-slot visited-subroutine cycle guard.
    inline int atkScanSubaction(PsaRawCmd* start, u16 subId, HitboxRef* out, int maxOut, AtkValidPtrFn isValidPtr)
    {
        if (start == NULL || out == NULL || maxOut <= 0 || isValidPtr == NULL || !isValidPtr(start))
        {
            return 0;
        }
        PsaRawCmd* callStack[kAtkScanMaxDepth];
        int depth = 0;
        const PsaRawCmd* visited[kAtkScanMaxVisited];
        int visitedCount = 0;

        PsaRawCmd* cur = start;
        int found = 0;
        int steps = 0;
        while (steps < kAtkScanMaxCmds && found < maxOut)
        {
            if (!isValidPtr(cur) || (reinterpret_cast<u32>(cur) & 3u) != 0u)
            {
                break;
            }
            steps++;
            u32 hdr = cur->header;
            u32 op = hdr & kAtkCmdMask;
            if (op == kAtkCmdEnd)
            {
                if (depth > 0)
                {
                    cur = callStack[--depth];
                    continue;
                }
                break;
            }
            if (op == kAtkCmdReturn)
            {
                if (depth > 0)
                {
                    cur = callStack[--depth];
                    continue;
                }
                break;
            }
            if (op == kAtkCmdCall || op == kAtkCmdGoto)
            {
                PsaRawArg* args = cur->args;
                PsaRawCmd* target = NULL;
                if (isValidPtr(args) && (reinterpret_cast<u32>(args) & 3u) == 0u && args[0].argType == kAtkArgPtr)
                {
                    target = reinterpret_cast<PsaRawCmd*>(args[0].data);
                }
                bool already = false;
                if (target != NULL && isValidPtr(target) && (reinterpret_cast<u32>(target) & 3u) == 0u)
                {
                    for (int v = 0; v < visitedCount; v++)
                    {
                        if (visited[v] == target)
                        {
                            already = true;
                            break;
                        }
                    }
                    if (!already && (op == kAtkCmdGoto || depth < kAtkScanMaxDepth))
                    {
                        if (visitedCount < kAtkScanMaxVisited)
                        {
                            visited[visitedCount++] = target;
                        }
                        if (op == kAtkCmdCall)
                        {
                            callStack[depth++] = cur + 1;
                        }
                        cur = target;
                        continue;
                    }
                }
                if (op == kAtkCmdGoto)
                {
                    if (depth > 0)
                    {
                        cur = callStack[--depth];
                        continue;
                    }
                    break;
                }
                cur++;
                continue;
            }
            bool isSpecial = false;
            if (atkIsHitboxCmd(hdr, isSpecial))
            {
                PsaRawArg* args = cur->args;
                if (isValidPtr(args) && (reinterpret_cast<u32>(args) & 3u) == 0u)
                {
                    HitboxRef& r = out[found];
                    r.cmd = cur;
                    r.subId = subId;
                    r.cmdIdx = static_cast<u8>(found);
                    r.isSpecial = isSpecial ? 1u : 0u;
                    r.id = static_cast<u8>(args[0].data & 0xFFu);
                    r.inSubroutine = depth > 0 ? 1u : 0u;
                    r.pad[0] = 0u;
                    r.pad[1] = 0u;
                    found++;
                }
            }
            cur++;
        }
        return found;
    }

    // Integer-cents scalar formatter (exact match to psa_opcodes.cpp, safe for INT32_MIN).
    inline void atkFormatScalar(s32 raw, char* out, int outSize)
    {
        if (out == NULL || outSize <= 0)
        {
            return;
        }
        bool neg = raw < 0;
        u32 mag = neg ? (static_cast<u32>(-(raw + 1)) + 1u) : static_cast<u32>(raw);
        u32 whole = mag / 60000u;
        u32 rem = mag % 60000u;
        u32 cents = (rem * 100u + 30000u) / 60000u;
        if (cents >= 100u)
        {
            whole++;
            cents -= 100u;
        }
        if (cents == 0u)
        {
            snprintf(out, static_cast<size_t>(outSize), "%s%u", neg ? "-" : "", static_cast<unsigned>(whole));
        }
        else if ((cents % 10u) == 0u)
        {
            snprintf(out, static_cast<size_t>(outSize), "%s%u.%u", neg ? "-" : "", static_cast<unsigned>(whole),
                     static_cast<unsigned>(cents / 10u));
        }
        else
        {
            snprintf(out, static_cast<size_t>(outSize), "%s%u.%02u", neg ? "-" : "", static_cast<unsigned>(whole),
                     static_cast<unsigned>(cents));
        }
        out[outSize - 1] = '\0';
    }

    inline void atkFormatArgValue(u8 argIdx, u32 argType, u32 data, char* out, int outSize)
    {
        if (out == NULL || outSize <= 0)
        {
            return;
        }
        if (argType == kAtkArgVar)
        {
            char varBuf[32];
            psaFormatArg(argType, data, varBuf, sizeof(varBuf));
            snprintf(out, static_cast<size_t>(outSize), "VAR(%s)", varBuf);
            out[outSize - 1] = '\0';
            return;
        }
        if (argType == kAtkArgScalar || atkExpectedArgType(argIdx) == kAtkArgScalar)
        {
            atkFormatScalar(static_cast<s32>(data), out, outSize);
            return;
        }
        if (argIdx == 12u || argIdx == 14u)
        {
            snprintf(out, static_cast<size_t>(outSize), "0x%08X", static_cast<unsigned>(data));
            out[outSize - 1] = '\0';
            return;
        }
        snprintf(out, static_cast<size_t>(outSize), "%d", static_cast<int>(static_cast<s32>(data)));
        out[outSize - 1] = '\0';
    }

    inline int atkAppendStr(char* out, int outSize, int pos, const char* text)
    {
        if (out == NULL || outSize <= 0 || text == NULL || pos < 0 || pos >= outSize)
        {
            return pos;
        }
        while (*text != '\0' && pos + 1 < outSize)
        {
            out[pos++] = *text++;
        }
        out[pos] = '\0';
        return pos;
    }

    // Pure [ATKDIFF] formatter emitting one ASCII line per dirty PatchEntry.
    // Returns bytes written (excluding NUL), 0 if core.patchCount == 0 or outSize <= 1.
    static inline int atkFormatDiff(const AttackEditorCore& core, const char* fighterName, AtkSubNameFn subNameFn,
                                    void* ctx, char* out, int outSize)
    {
        if (out == NULL || outSize <= 0)
        {
            return 0;
        }
        out[0] = '\0';
        if (core.patchCount == 0u || outSize <= 1)
        {
            return 0;
        }
        static const char* const kArgNames[15] = {
            "id", "dmg", "ang", "kbg", "bkb", "size", "offX", "offY",
            "offZ", "trip", "hitlag", "sdi", "flags", "rehit", "sflags"
        };
        const char* fName = (fighterName != NULL && fighterName[0] != '\0') ? fighterName : "Fighter";
        int pos = 0;
        for (u16 i = 0u; i < core.patchCount && pos + 1 < outSize; i++)
        {
            const PatchEntry& pe = core.patches[i];
            if (pe.addr == NULL || pe.argIdx >= 15u)
            {
                continue;
            }
            u32 curType = pe.addr[0];
            u32 curData = pe.addr[1];
            if (curType == pe.origType && curData == pe.origData)
            {
                continue;
            }
            const char* subName = subNameFn != NULL ? subNameFn(ctx, pe.subId) : NULL;
            char head[72];
            if (subName != NULL && subName[0] != '\0')
            {
                snprintf(head, sizeof(head), "[ATKDIFF] %s sub=0x%03X(%s) hb=%u ", fName,
                         static_cast<unsigned>(pe.subId), subName, static_cast<unsigned>(pe.cmdIdx));
            }
            else
            {
                snprintf(head, sizeof(head), "[ATKDIFF] %s sub=0x%03X hb=%u ", fName,
                         static_cast<unsigned>(pe.subId), static_cast<unsigned>(pe.cmdIdx));
            }
            head[sizeof(head) - 1] = '\0';

            char body[96];
            body[0] = '\0';
            if (pe.origType == kAtkArgInt && curType == kAtkArgInt && (pe.argIdx == 0u || pe.argIdx == 3u || pe.argIdx == 4u))
            {
                int bpos = 0;
                if (pe.argIdx == 0u)
                {
                    u16 ob = static_cast<u16>((pe.origData >> 16) & 0xFFFFu);
                    u16 nb = static_cast<u16>((curData >> 16) & 0xFFFFu);
                    u8 og = static_cast<u8>((pe.origData >> 8) & 0xFFu);
                    u8 ng = static_cast<u8>((curData >> 8) & 0xFFu);
                    u8 oi = static_cast<u8>(pe.origData & 0xFFu);
                    u8 ni = static_cast<u8>(curData & 0xFFu);
                    char seg[32];
                    if (ob != nb)
                    {
                        snprintf(seg, sizeof(seg), "bone: %u -> %u", static_cast<unsigned>(ob), static_cast<unsigned>(nb));
                        bpos = atkAppendStr(body, sizeof(body), bpos, seg);
                    }
                    if (og != ng)
                    {
                        if (bpos > 0) bpos = atkAppendStr(body, sizeof(body), bpos, ", ");
                        snprintf(seg, sizeof(seg), "grp: %u -> %u", static_cast<unsigned>(og), static_cast<unsigned>(ng));
                        bpos = atkAppendStr(body, sizeof(body), bpos, seg);
                    }
                    if (oi != ni)
                    {
                        if (bpos > 0) bpos = atkAppendStr(body, sizeof(body), bpos, ", ");
                        snprintf(seg, sizeof(seg), "id: %u -> %u", static_cast<unsigned>(oi), static_cast<unsigned>(ni));
                        bpos = atkAppendStr(body, sizeof(body), bpos, seg);
                    }
                }
                else if (pe.argIdx == 3u)
                {
                    u16 ok = static_cast<u16>(pe.origData & 0xFFFFu);
                    u16 nk = static_cast<u16>(curData & 0xFFFFu);
                    u16 ow = static_cast<u16>((pe.origData >> 16) & 0xFFFFu);
                    u16 nw = static_cast<u16>((curData >> 16) & 0xFFFFu);
                    char seg[32];
                    if (ok != nk)
                    {
                        snprintf(seg, sizeof(seg), "kbg: %u -> %u", static_cast<unsigned>(ok), static_cast<unsigned>(nk));
                        bpos = atkAppendStr(body, sizeof(body), bpos, seg);
                    }
                    if (ow != nw)
                    {
                        if (bpos > 0) bpos = atkAppendStr(body, sizeof(body), bpos, ", ");
                        snprintf(seg, sizeof(seg), "wbkb: %u -> %u", static_cast<unsigned>(ow), static_cast<unsigned>(nw));
                        bpos = atkAppendStr(body, sizeof(body), bpos, seg);
                    }
                }
                else
                {
                    u16 ob = static_cast<u16>(pe.origData & 0xFFFFu);
                    u16 nb = static_cast<u16>(curData & 0xFFFFu);
                    s16 os = static_cast<s16>((pe.origData >> 16) & 0xFFFFu);
                    s16 ns = static_cast<s16>((curData >> 16) & 0xFFFFu);
                    char seg[32];
                    if (ob != nb)
                    {
                        snprintf(seg, sizeof(seg), "bkb: %u -> %u", static_cast<unsigned>(ob), static_cast<unsigned>(nb));
                        bpos = atkAppendStr(body, sizeof(body), bpos, seg);
                    }
                    if (os != ns)
                    {
                        if (bpos > 0) bpos = atkAppendStr(body, sizeof(body), bpos, ", ");
                        snprintf(seg, sizeof(seg), "shld: %d -> %d", static_cast<int>(os), static_cast<int>(ns));
                        bpos = atkAppendStr(body, sizeof(body), bpos, seg);
                    }
                }
            }
            if (body[0] == '\0')
            {
                char aBuf[40];
                char bBuf[40];
                atkFormatArgValue(pe.argIdx, pe.origType, pe.origData, aBuf, sizeof(aBuf));
                atkFormatArgValue(pe.argIdx, curType, curData, bBuf, sizeof(bBuf));
                snprintf(body, sizeof(body), "%s: %s -> %s", kArgNames[pe.argIdx], aBuf, bBuf);
                body[sizeof(body) - 1] = '\0';
            }

            pos = atkAppendStr(out, outSize, pos, head);
            pos = atkAppendStr(out, outSize, pos, body);
            pos = atkAppendStr(out, outSize, pos, "\n");
        }
        return pos;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
