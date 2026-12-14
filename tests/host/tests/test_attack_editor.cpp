// Host unit tests for Ripple's In-Game Attack Stat Editor backend
// (src/extra/attack_editor_core.h and src/extra/attack_editor.cpp).
#include <ft/ft_common_data_accesser.h>
#include <string.h>

#include "extra/attack_editor.h"
#include "extra/attack_editor_core.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/test.h"
#include "shared/game/mem.h"

using namespace tm;
using namespace tm::extra;

namespace {
    static int s_flushCalls = 0;

    static void recordFlush(void*, u32)
    {
        s_flushCalls++;
    }

    static bool hostValidPtr(const void* p)
    {
        return game::isRam(p);
    }

    static PsaRawCmd* makeHitboxCmd(bool special, u16 bone, u8 group, u8 id, s32 dmg, s32 angle, u16 wbkb, u16 kbg,
                                    s16 shieldDmg, u16 bkb, float size, u32 flags, u16 rehit = 0, u32 sflags = 0)
    {
        int argc = special ? 15 : 13;
        PsaRawArg* args = static_cast<PsaRawArg*>(host::mem::alloc(static_cast<u32>(argc * sizeof(PsaRawArg)), 8));
        memset(args, 0, static_cast<size_t>(argc) * sizeof(PsaRawArg));
        for (int i = 0; i < argc; i++)
        {
            args[i].argType = atkExpectedArgType(static_cast<u8>(i));
        }
        args[0].data = atkPackArg0(bone, group, id);
        args[1].data = static_cast<u32>(dmg);
        args[2].data = static_cast<u32>(angle);
        args[3].data = atkPackArg3(wbkb, kbg);
        args[4].data = atkPackArg4(shieldDmg, bkb);
        args[5].data = static_cast<u32>(atkFloatToScalar(size));
        args[6].data = static_cast<u32>(atkFloatToScalar(1.25f));
        args[7].data = static_cast<u32>(atkFloatToScalar(-0.5f));
        args[8].data = static_cast<u32>(atkFloatToScalar(0.0f));
        args[9].data = static_cast<u32>(atkFloatToScalar(0.15f));
        args[10].data = static_cast<u32>(atkFloatToScalar(1.0f));
        args[11].data = static_cast<u32>(atkFloatToScalar(1.0f));
        args[12].data = flags;
        if (special)
        {
            args[13].data = static_cast<u32>(rehit);
            args[14].data = sflags;
        }
        PsaRawCmd* cmd = static_cast<PsaRawCmd*>(host::mem::alloc(sizeof(PsaRawCmd) * 2u, 8));
        cmd[0].header = special ? kAtkCmdHitbox15 : kAtkCmdHitbox13;
        cmd[0].args = args;
        cmd[1].header = kAtkCmdEnd;
        cmd[1].args = NULL;
        return cmd;
    }

    static const char* fakeSubName(void*, u16 subId)
    {
        if (subId == 0x062u)
        {
            return "AttackAirN";
        }
        if (subId == 0x057u)
        {
            return "AttackS4S";
        }
        return NULL;
    }
}

TEST(attack_editor, scalar_fixed_point_rounding_and_bounds)
{
    CHECK_EQ(0, atkFloatToScalar(0.0f));
    CHECK_EQ(90000, atkFloatToScalar(1.5f));
    CHECK_EQ(-15000, atkFloatToScalar(-0.25f));
    CHECK_EQ(1, atkFloatToScalar(0.00001f));
    CHECK_EQ(-1, atkFloatToScalar(-0.00001f));
    float nanVal = 0.0f;
    u32 nanBits = 0x7FC00000u;
    memcpy(&nanVal, &nanBits, sizeof(nanVal));
    CHECK_EQ(0, atkFloatToScalar(nanVal));
    CHECK_EQ(2100000000, atkFloatToScalar(1e9f));
    CHECK_EQ(-2100000000, atkFloatToScalar(-1e9f));
    CHECK_NEAR(1.5f, atkScalarToFloat(90000), 1e-6f);
    CHECK_NEAR(-0.25f, atkScalarToFloat(-15000), 1e-6f);

    char buf[32];
    atkFormatScalar(0, buf, sizeof(buf));
    CHECK_STR("0", buf);
    atkFormatScalar(120000, buf, sizeof(buf));
    CHECK_STR("2", buf);
    atkFormatScalar(107400, buf, sizeof(buf));
    CHECK_STR("1.79", buf);
    atkFormatScalar(-15000, buf, sizeof(buf));
    CHECK_STR("-0.25", buf);
    atkFormatScalar(static_cast<s32>(0x80000000u), buf, sizeof(buf));
    CHECK_EQ('-', buf[0]);
}

TEST(attack_editor, decode_encode_hitbox13_and_hitbox15_bitfields)
{
    PsaRawCmd* c13 = makeHitboxCmd(false, 0x01Au, 2u, 1u, 12, 361, 40u, 100u, -3, 30u, 4.5f, 0x10000123u);
    HitboxStats s13;
    CHECK(atkDecodeHitbox(c13, s13));
    CHECK_EQ(0, s13.isSpecial);
    CHECK_EQ(0x01Au, s13.bone);
    CHECK_EQ(2u, s13.group);
    CHECK_EQ(1u, s13.id);
    CHECK_EQ(12, s13.damage);
    CHECK_EQ(361, s13.angle);
    CHECK_EQ(40u, s13.wbkb);
    CHECK_EQ(100u, s13.kbg);
    CHECK_EQ(-3, s13.shieldDmg);
    CHECK_EQ(30u, s13.bkb);
    CHECK_NEAR(4.5f, s13.size, 1e-4f);
    CHECK_EQ(0x10000123u, s13.flags);
    CHECK_EQ(0u, s13.varMask);

    AttackEditorCore core;
    atkCoreReset(core);
    CHECK_EQ(kAtkErrNotSpecial, atkPatchFieldInt(core, c13, 0x062u, 0u, kFieldRehit, 4, false));
    CHECK_EQ(kAtkErrNotSpecial, atkPatchFieldInt(core, c13, 0x062u, 0u, kFieldSpecialFlags, 1, false));
    // Editing KBG must preserve WBKB; editing BKB must preserve negative shieldDmg.
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c13, 0x062u, 0u, kFieldKbg, 115, false));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c13, 0x062u, 0u, kFieldBkb, 45, false));
    u32 toggled = atkSetFlagBit(s13.flags, kAtkFlagRebound, false);
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c13, 0x062u, 0u, kFieldFlags, static_cast<s32>(toggled), false));
    CHECK(atkDecodeHitbox(c13, s13));
    CHECK_EQ(115u, s13.kbg);
    CHECK_EQ(40u, s13.wbkb);
    CHECK_EQ(45u, s13.bkb);
    CHECK_EQ(-3, s13.shieldDmg);
    CHECK_EQ(0x00000123u, s13.flags);

    PsaRawCmd* c15 = makeHitboxCmd(true, 0x008u, 0u, 3u, 8, 270, 0u, 85u, 4, 25u, 3.25f, 0x10000005u, 6u,
                                   kAtkSpecFlagFrontOnly | 0x00000011u);
    HitboxStats s15;
    CHECK(atkDecodeHitbox(c15, s15));
    CHECK_EQ(1, s15.isSpecial);
    CHECK_EQ(6u, s15.rehitRate);
    CHECK_EQ(kAtkSpecFlagFrontOnly | 0x00000011u, s15.specialFlags);
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c15, 0x063u, 0u, kFieldRehit, 3, false));
    u32 sf2 = atkSetFlagBit(s15.specialFlags, kAtkSpecFlagFrontOnly, false);
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c15, 0x063u, 0u, kFieldSpecialFlags, static_cast<s32>(sf2), false));
    CHECK(atkDecodeHitbox(c15, s15));
    CHECK_EQ(3u, s15.rehitRate);
    CHECK_EQ(0x00000011u, s15.specialFlags);
}

TEST(attack_editor, subaction_scanner_follows_subroutines_and_blocks_cycles)
{
    PsaRawCmd* hbA = makeHitboxCmd(false, 1u, 0u, 0u, 10, 45, 0u, 90u, 0, 20u, 4.0f, 0u);
    PsaRawCmd* hbSub = makeHitboxCmd(true, 2u, 0u, 7u, 14, 270, 0u, 100u, 2, 30u, 5.0f, 0u, 4u, 0u);

    // Subroutine with hitbox + self-recursive Call cycle + Return.
    PsaRawCmd* sub = static_cast<PsaRawCmd*>(host::mem::alloc(sizeof(PsaRawCmd) * 3u, 8));
    PsaRawArg* selfArg = static_cast<PsaRawArg*>(host::mem::alloc(sizeof(PsaRawArg), 8));
    selfArg->argType = kAtkArgPtr;
    selfArg->data = reinterpret_cast<u32>(sub);
    sub[0] = hbSub[0];
    sub[1].header = kAtkCmdCall;
    sub[1].args = selfArg;
    sub[2].header = kAtkCmdReturn;
    sub[2].args = NULL;

    // Main script: direct hitbox -> Call sub -> End.
    PsaRawCmd* mainScript = static_cast<PsaRawCmd*>(host::mem::alloc(sizeof(PsaRawCmd) * 3u, 8));
    PsaRawArg* callArg = static_cast<PsaRawArg*>(host::mem::alloc(sizeof(PsaRawArg), 8));
    callArg->argType = kAtkArgPtr;
    callArg->data = reinterpret_cast<u32>(sub);
    mainScript[0] = hbA[0];
    mainScript[1].header = kAtkCmdCall;
    mainScript[1].args = callArg;
    mainScript[2].header = kAtkCmdEnd;
    mainScript[2].args = NULL;

    HitboxRef refs[kAtkMaxSubHitboxes];
    int n = atkScanSubaction(mainScript, 0x062u, refs, kAtkMaxSubHitboxes, hostValidPtr);
    CHECK_EQ(2, n);
    CHECK_EQ(0u, refs[0].id);
    CHECK_EQ(0u, refs[0].inSubroutine);
    CHECK_EQ(0u, refs[0].isSpecial);
    CHECK_EQ(7u, refs[1].id);
    CHECK_EQ(1u, refs[1].inSubroutine);
    CHECK_EQ(1u, refs[1].isSpecial);
}

TEST(attack_editor, var_arg_rejection_and_explicit_override_rollback)
{
    PsaRawCmd* cmd = makeHitboxCmd(false, 4u, 0u, 0u, 12, 45, 0u, 100u, 0, 30u, 4.0f, 0u);
    cmd->args[1].argType = kAtkArgVar;
    cmd->args[1].data = 0x10000041u; // LA-Int[65]

    HitboxStats st;
    CHECK(atkDecodeHitbox(cmd, st));
    CHECK_EQ(static_cast<u16>(1u << 1), st.varMask);

    AttackEditorCore core;
    atkCoreReset(core);
    CHECK_EQ(kAtkErrVarArg, atkPatchFieldInt(core, cmd, 0x057u, 0u, kFieldDamage, 22, false));
    CHECK_EQ(kAtkArgVar, cmd->args[1].argType);
    CHECK_EQ(0x10000041u, cmd->args[1].data);
    CHECK_EQ(0u, core.patchCount);

    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmd, 0x057u, 0u, kFieldDamage, 22, true));
    CHECK_EQ(kAtkArgInt, cmd->args[1].argType);
    CHECK_EQ(22u, cmd->args[1].data);
    CHECK_EQ(1u, core.patchCount);

    CHECK(atkUndo(core));
    CHECK_EQ(kAtkArgVar, cmd->args[1].argType);
    CHECK_EQ(0x10000041u, cmd->args[1].data);
    CHECK_EQ(0u, atkDirtyCount(core));

    CHECK(atkRedo(core));
    CHECK_EQ(kAtkArgInt, cmd->args[1].argType);
    CHECK_EQ(22u, cmd->args[1].data);
    CHECK_EQ(1u, atkDirtyCount(core));

    CHECK_EQ(1, atkResetAll(core));
    CHECK_EQ(kAtkArgVar, cmd->args[1].argType);
    CHECK_EQ(0x10000041u, cmd->args[1].data);
    CHECK_EQ(0u, core.patchCount);
}

TEST(attack_editor, multi_patch_undo_redo_coalescing_and_reset_move)
{
    PsaRawCmd* subA = makeHitboxCmd(false, 1u, 0u, 0u, 10, 45, 0u, 100u, 0, 30u, 4.0f, 0u);
    PsaRawCmd* subB = makeHitboxCmd(false, 2u, 0u, 1u, 8, 60, 0u, 90u, 0, 25u, 3.5f, 0u);
    AttackEditorCore core;
    atkCoreReset(core);

    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, subA, 0x062u, 0u, kFieldDamage, 14, false));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, subA, 0x062u, 0u, kFieldDamage, 18, false));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, subA, 0x062u, 0u, kFieldDamage, 22, false));
    CHECK_EQ(1u, core.patchCount);
    CHECK_EQ(3u, core.historyLen);
    CHECK_EQ(3u, core.historyCursor);

    CHECK(atkUndo(core));
    CHECK_EQ(18u, subA->args[1].data);
    CHECK(atkUndo(core));
    CHECK_EQ(14u, subA->args[1].data);
    CHECK(atkUndo(core));
    CHECK_EQ(10u, subA->args[1].data);
    CHECK_EQ(0u, atkDirtyCount(core));
    CHECK(!atkUndo(core));

    CHECK(atkRedo(core));
    CHECK_EQ(14u, subA->args[1].data);
    CHECK(atkRedo(core));
    CHECK_EQ(18u, subA->args[1].data);
    // New edit truncates redo tail (22 is discarded).
    CHECK_EQ(kAtkOk, atkPatchFieldFloat(core, subB, 0x063u, 0u, kFieldSize, 5.25f, false));
    CHECK(!atkRedo(core));
    CHECK_EQ(2u, atkDirtyCount(core));

    CHECK_EQ(1, atkResetMove(core, 0x062u));
    CHECK_EQ(10u, subA->args[1].data);
    CHECK_EQ(static_cast<u32>(atkFloatToScalar(5.25f)), subB->args[5].data);
    CHECK_EQ(1u, atkDirtyCount(core));
    CHECK(atkUndo(core));
    CHECK_EQ(static_cast<u32>(atkFloatToScalar(3.5f)), subB->args[5].data);
    CHECK_EQ(0u, atkDirtyCount(core));
}

TEST(attack_editor, undo_after_manual_revert_preserves_factory_baseline_and_dirty_count)
{
    PsaRawCmd* cmd = makeHitboxCmd(false, 1u, 0u, 0u, 10, 45, 0u, 100u, 0, 30u, 4.0f, 0u);
    AttackEditorCore core;
    atkCoreReset(core);

    // 10 -> 15 -> 10 (manual revert to baseline) then Undo back to 15 must remain dirty and restore to 10.
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmd, 0x062u, 0u, kFieldDamage, 15, false));
    CHECK_EQ(1u, atkDirtyCount(core));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmd, 0x062u, 0u, kFieldDamage, 10, false));
    CHECK_EQ(0u, atkDirtyCount(core));
    CHECK(atkUndo(core));
    CHECK_EQ(15u, cmd->args[1].data);
    CHECK_EQ(1u, atkDirtyCount(core));
    CHECK(atkResetAll(core) >= 1);
    CHECK_EQ(10u, cmd->args[1].data);
    CHECK_EQ(0u, atkDirtyCount(core));

    // 10 -> 15 -> 20 -> 10 -> Undo(20) -> Undo(15) -> Redo(20) must preserve factory baseline 10 (not 15).
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmd, 0x062u, 0u, kFieldDamage, 15, false));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmd, 0x062u, 0u, kFieldDamage, 20, false));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmd, 0x062u, 0u, kFieldDamage, 10, false));
    CHECK(atkUndo(core));
    CHECK_EQ(20u, cmd->args[1].data);
    CHECK(atkUndo(core));
    CHECK_EQ(15u, cmd->args[1].data);
    CHECK(atkRedo(core));
    CHECK_EQ(20u, cmd->args[1].data);
    CHECK_EQ(1u, atkDirtyCount(core));
    CHECK(atkResetAll(core) >= 1);
    CHECK_EQ(10u, cmd->args[1].data);
    CHECK_EQ(0u, atkDirtyCount(core));
}

TEST(attack_editor, capacity_overflow_safety_at_128_distinct_args)
{
    AttackEditorCore core;
    atkCoreReset(core);
    PsaRawCmd* cmds[kAtkMaxPatches + 1];
    for (int i = 0; i < kAtkMaxPatches + 1; i++)
    {
        cmds[i] = makeHitboxCmd(false, 1u, 0u, 0u, 5 + i, 45, 0u, 100u, 0, 30u, 4.0f, 0u);
    }
    for (int i = 0; i < kAtkMaxPatches; i++)
    {
        CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmds[i], static_cast<u16>(i), 0u, kFieldDamage, 50 + i, false));
    }
    CHECK_EQ(static_cast<u16>(kAtkMaxPatches), core.patchCount);
    // 129th distinct PsaRawArg* MUST be rejected without mutating MEM2.
    CHECK_EQ(kAtkErrTableFull, atkPatchFieldInt(core, cmds[kAtkMaxPatches], 200u, 0u, kFieldDamage, 99, false));
    CHECK_EQ(static_cast<u32>(5 + kAtkMaxPatches), cmds[kAtkMaxPatches]->args[1].data);
    // Editing an ALREADY-tracked arg still succeeds.
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, cmds[0], 0u, 0u, kFieldDamage, 77, false));
    CHECK_EQ(77u, cmds[0]->args[1].data);

    CHECK_EQ(kAtkMaxPatches, atkResetAll(core));
    for (int i = 0; i < kAtkMaxPatches; i++)
    {
        CHECK_EQ(static_cast<u32>(5 + i), cmds[i]->args[1].data);
    }
    CHECK_EQ(0u, core.patchCount);
}

TEST(attack_editor, runtime_swap_and_detach_safety_with_freed_pac)
{
    g_ftCommonDataAccesser.reset();
    host::fakes::clearCacheOps();

    PsaRawCmd* sub0 = makeHitboxCmd(false, 3u, 0u, 0u, 11, 45, 0u, 100u, 0, 30u, 4.0f, 0u);
    // Build synthetic ftData with subactionFlags (+0x00), subactionMain (+0x30), subactionGfx (+0x34).
    u8* ftData = static_cast<u8*>(host::mem::alloc(0x40, 8));
    memset(ftData, 0, 0x40);
    u32* subTable = static_cast<u32*>(host::mem::alloc(sizeof(u32) * 4u, 8));
    subTable[0] = reinterpret_cast<u32>(sub0);
    subTable[1] = 0u;
    // subGfx immediately follows 2 entries -> subactionCount == 2.
    u32* subGfx = subTable + 2;
    u32* subFlags = static_cast<u32*>(host::mem::alloc(sizeof(u32) * 4u, 8));
    char* nameStr = static_cast<char*>(host::mem::alloc(16, 4));
    strcpy(nameStr, "AttackAirN");
    subFlags[0] = 0u;
    subFlags[1] = reinterpret_cast<u32>(nameStr);
    subFlags[2] = 0u;
    subFlags[3] = 0u;

    *reinterpret_cast<u32*>(ftData + 0x00u) = reinterpret_cast<u32>(subFlags);
    *reinterpret_cast<u32*>(ftData + 0x30u) = reinterpret_cast<u32>(subTable);
    *reinterpret_cast<u32*>(ftData + 0x34u) = reinterpret_cast<u32>(subGfx);
    g_ftCommonDataAccesser.setData(Fighter_Mario, ftData);

    attackEditorAttach();
    CHECK(attackEditorBindFighter(Fighter_Mario));
    CHECK_EQ(Fighter_Mario, attackEditorBoundFighter());
    CHECK_EQ(2u, attackEditorSubactionCount());
    CHECK_STR("AttackAirN", attackEditorSubactionName(0u));

    HitboxRef refs[8];
    CHECK_EQ(1, attackEditorScanSubaction(0u, refs, 8));
    CHECK_EQ(kAtkOk, attackEditorPatchInt(refs[0], kFieldDamage, 19));
    CHECK_EQ(19u, sub0->args[1].data);
    CHECK_EQ(1u, attackEditorDirtyCount());
    CHECK(host::fakes::cacheOpCount() >= 1);

    // Simulate freed/swapped .pac: clear g_ftCommonDataAccesser and write sentinel to old arg.
    g_ftCommonDataAccesser.setData(Fighter_Mario, NULL);
    sub0->args[1].data = 0xDEADBEEFu;
    attackEditorPrepareSwap();
    CHECK_EQ(0xDEADBEEFu, sub0->args[1].data); // MUST NOT overwrite freed memory!
    CHECK_EQ(-1, attackEditorBoundFighter());

    // Re-register resident .pac, edit, and verify PrepareSwap restores cleanly while resident.
    sub0->args[1].data = 11u;
    g_ftCommonDataAccesser.setData(Fighter_Mario, ftData);
    CHECK(attackEditorBindFighter(Fighter_Mario));
    CHECK_EQ(kAtkOk, attackEditorPatchInt(refs[0], kFieldDamage, 25));
    CHECK_EQ(25u, sub0->args[1].data);
    attackEditorPrepareSwap();
    CHECK_EQ(11u, sub0->args[1].data);
    attackEditorDetach();
    g_ftCommonDataAccesser.reset();
}

TEST(attack_editor, atkdiff_formatting_and_buffer_truncation)
{
    AttackEditorCore core;
    atkCoreReset(core);
    char buf[512];
    CHECK_EQ(0, atkFormatDiff(core, "Mario", fakeSubName, NULL, buf, sizeof(buf)));
    CHECK_STR("", buf);

    PsaRawCmd* c1 = makeHitboxCmd(false, 2u, 0u, 0u, 12, 361, 0u, 100u, 0, 30u, 4.5f, 0x10000123u);
    PsaRawCmd* c2 = makeHitboxCmd(false, 2u, 0u, 0u, 12, 361, 0u, 100u, 0, 30u, 4.5f, 0x10000123u);
    c2->args[1].argType = kAtkArgVar;
    c2->args[1].data = 0x10000041u; // LA-Int[65]

    s_flushCalls = 0;
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c1, 0x062u, 0u, kFieldDamage, 15, false, recordFlush));
    CHECK_EQ(kAtkOk, atkPatchFieldFloat(core, c1, 0x062u, 0u, kFieldSize, 5.25f, false, recordFlush));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c1, 0x062u, 0u, kFieldBkb, 45, false, recordFlush));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c1, 0x062u, 0u, kFieldShieldDmg, 4, false, recordFlush));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, c2, 0x057u, 0u, kFieldDamage, 18, true, recordFlush));
    CHECK_EQ(5, s_flushCalls);

    int len = atkFormatDiff(core, "Mario", fakeSubName, NULL, buf, sizeof(buf));
    CHECK(len > 0);
    CHECK(strstr(buf, "[ATKDIFF] Mario sub=0x062(AttackAirN) hb=0 dmg: 12 -> 15\n") != NULL);
    CHECK(strstr(buf, "[ATKDIFF] Mario sub=0x062(AttackAirN) hb=0 size: 4.5 -> 5.25\n") != NULL);
    CHECK(strstr(buf, "[ATKDIFF] Mario sub=0x062(AttackAirN) hb=0 bkb: 30 -> 45, shld: 0 -> 4\n") != NULL);
    CHECK(strstr(buf, "[ATKDIFF] Mario sub=0x057(AttackS4S) hb=0 dmg: VAR(") != NULL);
    CHECK(strstr(buf, ") -> 18\n") != NULL);

    // Tight truncation buffers must never overrun and always NUL-terminate.
    char tiny[17];
    memset(tiny, 0x5A, sizeof(tiny));
    CHECK_EQ(0, atkFormatDiff(core, "Mario", fakeSubName, NULL, tiny, 0));
    CHECK_EQ(0x5A, tiny[0]);
    CHECK_EQ(0, atkFormatDiff(core, "Mario", fakeSubName, NULL, tiny, 1));
    CHECK_EQ('\0', tiny[0]);
    int tlen = atkFormatDiff(core, "Mario", fakeSubName, NULL, tiny, 16);
    CHECK_EQ(15, tlen);
    CHECK_EQ('\0', tiny[15]);
    CHECK_EQ(0x5A, tiny[16]);
}

TEST(attack_editor, shared_subroutine_reset_move_and_dirty_count_prevent_orphan_history)
{
    g_ftCommonDataAccesser.reset();
    host::fakes::clearCacheOps();

    // Shared PSA subroutine containing one hitbox (dmg 10) called by BOTH sub0 and sub1,
    // plus an unrelated sub2 hitbox (dmg 5).
    PsaRawCmd* hbShared = makeHitboxCmd(false, 2u, 0u, 0u, 10, 45, 0u, 100u, 0, 30u, 4.0f, 0u);
    PsaRawCmd* subShared = static_cast<PsaRawCmd*>(host::mem::alloc(sizeof(PsaRawCmd) * 2u, 8));
    subShared[0] = hbShared[0];
    subShared[1].header = kAtkCmdReturn;
    subShared[1].args = NULL;

    PsaRawArg* callArgA = static_cast<PsaRawArg*>(host::mem::alloc(sizeof(PsaRawArg), 8));
    callArgA->argType = kAtkArgPtr;
    callArgA->data = reinterpret_cast<u32>(subShared);
    PsaRawCmd* scriptA = static_cast<PsaRawCmd*>(host::mem::alloc(sizeof(PsaRawCmd) * 2u, 8));
    scriptA[0].header = kAtkCmdCall;
    scriptA[0].args = callArgA;
    scriptA[1].header = kAtkCmdEnd;
    scriptA[1].args = NULL;

    PsaRawArg* callArgB = static_cast<PsaRawArg*>(host::mem::alloc(sizeof(PsaRawArg), 8));
    callArgB->argType = kAtkArgPtr;
    callArgB->data = reinterpret_cast<u32>(subShared);
    PsaRawCmd* scriptB = static_cast<PsaRawCmd*>(host::mem::alloc(sizeof(PsaRawCmd) * 2u, 8));
    scriptB[0].header = kAtkCmdCall;
    scriptB[0].args = callArgB;
    scriptB[1].header = kAtkCmdEnd;
    scriptB[1].args = NULL;

    PsaRawCmd* scriptC = makeHitboxCmd(false, 3u, 0u, 1u, 5, 60, 0u, 90u, 0, 20u, 3.0f, 0u);

    u8* ftData = static_cast<u8*>(host::mem::alloc(0x40, 8));
    memset(ftData, 0, 0x40);
    u32* subTable = static_cast<u32*>(host::mem::alloc(sizeof(u32) * 4u, 8));
    subTable[0] = reinterpret_cast<u32>(scriptA);
    subTable[1] = reinterpret_cast<u32>(scriptB);
    subTable[2] = reinterpret_cast<u32>(scriptC);
    u32 subMainAddr = reinterpret_cast<u32>(subTable);
    u32 subGfxAddr = reinterpret_cast<u32>(&subTable[3]);
    memcpy(ftData + 0x30, &subMainAddr, 4);
    memcpy(ftData + 0x34, &subGfxAddr, 4);
    g_ftCommonDataAccesser.setData(Fighter_Mario, ftData);

    attackEditorAttach();
    CHECK(attackEditorBindFighter(Fighter_Mario));

    HitboxRef refsA[kAtkMaxSubHitboxes];
    HitboxRef refsB[kAtkMaxSubHitboxes];
    HitboxRef refsC[kAtkMaxSubHitboxes];
    CHECK_EQ(1, attackEditorScanSubaction(0u, refsA, kAtkMaxSubHitboxes));
    CHECK_EQ(1, attackEditorScanSubaction(1u, refsB, kAtkMaxSubHitboxes));
    CHECK_EQ(1, attackEditorScanSubaction(2u, refsC, kAtkMaxSubHitboxes));
    CHECK_EQ(refsA[0].cmd, refsB[0].cmd);

    // Edit shared hitbox under sub0 (10 -> 15): BOTH sub0 and sub1 must report 1 dirty field!
    CHECK_EQ(kAtkOk, attackEditorPatchInt(refsA[0], kFieldDamage, 15));
    CHECK_EQ(1u, attackEditorMoveDirtyCount(0u));
    CHECK_EQ(1u, attackEditorMoveDirtyCount(1u));
    CHECK_EQ(0u, attackEditorMoveDirtyCount(2u));

    // Edit shared hitbox again under sub1 (15 -> 20) and unrelated sub2 (5 -> 9).
    CHECK_EQ(kAtkOk, attackEditorPatchInt(refsB[0], kFieldDamage, 20));
    CHECK_EQ(kAtkOk, attackEditorPatchInt(refsC[0], kFieldDamage, 9));
    CHECK_EQ(2u, attackEditorDirtyCount());
    CHECK_EQ(1u, attackEditorMoveDirtyCount(0u));
    CHECK_EQ(1u, attackEditorMoveDirtyCount(1u));
    CHECK_EQ(1u, attackEditorMoveDirtyCount(2u));

    // Reset Move on sub1 (the second sharer): restores shared hitbox to 10, prunes ALL
    // history steps for the shared address (zero orphans), and preserves sub2's edit + undo!
    CHECK_EQ(1, attackEditorResetMove(1u));
    CHECK_EQ(10u, subShared[0].args[1].data);
    CHECK_EQ(9u, scriptC[0].args[1].data);
    CHECK_EQ(0u, attackEditorMoveDirtyCount(0u));
    CHECK_EQ(0u, attackEditorMoveDirtyCount(1u));
    CHECK_EQ(1u, attackEditorMoveDirtyCount(2u));
    CHECK_EQ(1u, attackEditorDirtyCount());

    // Undo now undoes ONLY sub2 (9 -> 5) and stops; shared hitbox MUST stay 10!
    CHECK(attackEditorUndo());
    CHECK_EQ(5u, scriptC[0].args[1].data);
    CHECK_EQ(10u, subShared[0].args[1].data);
    CHECK(!attackEditorUndo());
    CHECK_EQ(0u, attackEditorDirtyCount());

    // Pure core: editing shared cmd under subA then subB, then resetting subA must leave
    // zero orphaned subB undo steps that would re-dirty MEM2 without a PatchEntry.
    AttackEditorCore core;
    atkCoreReset(core);
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, &subShared[0], 0x062u, 0u, kFieldDamage, 14, false));
    CHECK_EQ(kAtkOk, atkPatchFieldInt(core, &subShared[0], 0x063u, 0u, kFieldDamage, 22, false));
    CHECK_EQ(1, atkResetMove(core, 0x062u));
    CHECK_EQ(10u, subShared[0].args[1].data);
    CHECK_EQ(0u, core.patchCount);
    CHECK_EQ(0u, core.historyLen);
    CHECK_EQ(0u, core.historyCursor);
    CHECK(!atkUndo(core));
    CHECK_EQ(10u, subShared[0].args[1].data);

    attackEditorDetach();
    g_ftCommonDataAccesser.reset();
}
