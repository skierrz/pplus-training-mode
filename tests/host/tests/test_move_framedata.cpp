#include <string.h>

#include "extra/move_framedata_core.h"
#include "host/test.h"

namespace {
using namespace tm::extra;

// Builds big-endian AnimCmd bytecode + argument tables in a flat byte buffer
// mapped at a realistic Wii MEM2 base address for host unit testing.
struct BeScript {
    enum {
        kBufSize = 8192u,
        kArgStart = 4096u
    };

    u8 buf[kBufSize];
    u32 baseAddr;
    u32 cmdOff;
    u32 argOff;

    void reset(u32 base = 0x90100000u)
    {
        memset(buf, 0, sizeof(buf));
        baseAddr = base;
        cmdOff = 0u;
        argOff = kArgStart;
    }

    MoveBeBuffer view() const
    {
        MoveBeBuffer b;
        b.data = buf;
        b.size = kBufSize;
        b.baseAddr = baseAddr;
        return b;
    }

    u32 curAddr() const
    {
        return baseAddr + cmdOff;
    }

    void putBe32(u32 off, u32 v)
    {
        buf[off + 0u] = static_cast<u8>((v >> 24) & 0xFFu);
        buf[off + 1u] = static_cast<u8>((v >> 16) & 0xFFu);
        buf[off + 2u] = static_cast<u8>((v >> 8) & 0xFFu);
        buf[off + 3u] = static_cast<u8>(v & 0xFFu);
    }

    static u32 scalar(float f)
    {
        float scaled = f * 60000.0f;
        s32 iv = scaled >= 0.0f ? static_cast<s32>(scaled + 0.5f) : static_cast<s32>(scaled - 0.5f);
        return static_cast<u32>(iv);
    }

    u32 pushArgs(const u32* types, const u32* vals, u32 count)
    {
        if (count == 0u)
        {
            return 0u;
        }
        u32 addr = baseAddr + argOff;
        for (u32 i = 0u; i < count; i++)
        {
            putBe32(argOff, types[i]);
            argOff += 4u;
            putBe32(argOff, vals[i]);
            argOff += 4u;
        }
        return addr;
    }

    u32 emitRaw(u8 grp, u8 ty, u8 argc, u32 argAddr)
    {
        u32 addr = baseAddr + cmdOff;
        u32 head = (static_cast<u32>(grp) << 24) | (static_cast<u32>(ty) << 16) | (static_cast<u32>(argc) << 8);
        putBe32(cmdOff, head);
        cmdOff += 4u;
        putBe32(cmdOff, argAddr);
        cmdOff += 4u;
        return addr;
    }

    u32 emit0(u8 grp, u8 ty)
    {
        return emitRaw(grp, ty, 0u, 0u);
    }

    u32 emit1(u8 grp, u8 ty, u32 t0, u32 v0, u32* outArgAddr = NULL)
    {
        u32 types[1] = {t0};
        u32 vals[1] = {v0};
        u32 a = pushArgs(types, vals, 1u);
        if (outArgAddr != NULL)
        {
            *outArgAddr = a;
        }
        return emitRaw(grp, ty, 1u, a);
    }

    u32 emit2(u8 grp, u8 ty, u32 t0, u32 v0, u32 t1, u32 v1)
    {
        u32 types[2] = {t0, t1};
        u32 vals[2] = {v0, v1};
        return emitRaw(grp, ty, 2u, pushArgs(types, vals, 2u));
    }

    void patchArgVal(u32 argAddr, u32 idx, u32 newVal)
    {
        u32 off = (argAddr - baseAddr) + idx * 8u + 4u;
        putBe32(off, newVal);
    }

    u32 end() { return emit0(0x00u, 0x00u); }
    u32 syncWait(float f) { return emit1(0x00u, 0x01u, kMoveArgScalar, scalar(f)); }
    u32 asyncWait(float f) { return emit1(0x00u, 0x02u, kMoveArgScalar, scalar(f)); }
    u32 setLoop(s32 cnt) { return emit1(0x00u, 0x04u, kMoveArgInt, static_cast<u32>(cnt)); }
    u32 execLoop() { return emit0(0x00u, 0x05u); }
    u32 loopBreak() { return emit0(0x00u, 0x06u); }
    u32 subroutine(u32 target, u32* argAddr = NULL) { return emit1(0x00u, 0x07u, kMoveArgPtr, target, argAddr); }
    u32 ret() { return emit0(0x00u, 0x08u); }
    u32 gotoAddr(u32 target, u32* argAddr = NULL) { return emit1(0x00u, 0x09u, kMoveArgPtr, target, argAddr); }
    u32 ifCmd() { return emit0(0x00u, 0x0Au); }
    u32 elseCmd() { return emit0(0x00u, 0x0Eu); }
    u32 endIf() { return emit0(0x00u, 0x0Fu); }
    u32 fsm(float speed) { return emit1(0x04u, 0x07u, kMoveArgScalar, scalar(speed)); }
    u32 fsmMul(float mult) { return emit2(0x04u, 0x07u, kMoveArgScalar, scalar(mult), kMoveArgInt, 1u); }
    u32 changeDmg(u32 id, s32 dmg) { return emit2(0x06u, 0x01u, kMoveArgInt, id, kMoveArgInt, static_cast<u32>(dmg)); }
    u32 addDmg(u32 id, s32 delta) { return emit2(0x06u, 0x14u, kMoveArgInt, id, kMoveArgInt, static_cast<u32>(delta)); }
    u32 mulDmg(float mult) { return emit1(0x06u, 0x16u, kMoveArgScalar, scalar(mult)); }
    u32 deleteHitbox(u32 id) { return emit1(0x06u, 0x03u, kMoveArgInt, id); }
    u32 terminate() { return emit0(0x06u, 0x04u); }
    u32 bodyState(u32 state) { return emit1(0x06u, 0x05u, kMoveArgInt, state); }
    u32 undoBoneState() { return emit0(0x06u, 0x06u); }
    u32 boneState(u32 bone, u32 state) { return emit2(0x06u, 0x08u, kMoveArgInt, bone, kMoveArgInt, state); }
    u32 catchBox(u32 id) { return emit1(0x06u, 0x0Au, kMoveArgInt, id); }
    u32 deleteCatch(u32 id) { return emit1(0x06u, 0x0Cu, kMoveArgInt, id); }
    u32 terminateCatch() { return emit0(0x06u, 0x0Du); }
    u32 throwRelease() { return emit0(0x06u, 0x0Fu); }
    u32 bitSet(u32 varId) { return emit1(0x12u, 0x0Au, kMoveArgVar, varId); }
    u32 bitClear(u32 varId) { return emit1(0x12u, 0x0Bu, kMoveArgVar, varId); }
    u32 armor(u32 type, float threshold) { return emit2(0x1Eu, 0x00u, kMoveArgInt, type, kMoveArgScalar, scalar(threshold)); }
    u32 allowInterrupt() { return emit0(0x64u, 0x00u); }

    u32 emitHitboxOp(u8 ty, u8 id, u16 bone, s32 dmg, s32 angle, u16 kbg, u16 wbkb, u16 bkb, s16 shieldDmg,
                     float size, float tripChance, float hitlag, float sdi, u32 flags, bool isSpecial,
                     u16 rehitRate, u32 specialFlags)
    {
        u32 types[15];
        u32 vals[15];
        types[0] = kMoveArgInt;    vals[0] = (static_cast<u32>(bone) << 16) | static_cast<u32>(id);
        types[1] = kMoveArgInt;    vals[1] = static_cast<u32>(dmg);
        types[2] = kMoveArgInt;    vals[2] = static_cast<u32>(angle);
        types[3] = kMoveArgInt;    vals[3] = (static_cast<u32>(wbkb) << 16) | static_cast<u32>(kbg);
        types[4] = kMoveArgInt;    vals[4] = (static_cast<u32>(static_cast<u16>(shieldDmg)) << 16) | static_cast<u32>(bkb);
        types[5] = kMoveArgScalar; vals[5] = scalar(size);
        types[6] = kMoveArgScalar; vals[6] = 0u;
        types[7] = kMoveArgScalar; vals[7] = 0u;
        types[8] = kMoveArgScalar; vals[8] = 0u;
        types[9] = kMoveArgScalar; vals[9] = scalar(tripChance);
        types[10] = kMoveArgScalar; vals[10] = scalar(hitlag);
        types[11] = kMoveArgScalar; vals[11] = scalar(sdi);
        types[12] = kMoveArgInt;   vals[12] = flags;
        types[13] = kMoveArgInt;   vals[13] = static_cast<u32>(rehitRate);
        types[14] = kMoveArgInt;   vals[14] = specialFlags;
        u32 argc = isSpecial ? 15u : 13u;
        return emitRaw(0x06u, ty, static_cast<u8>(argc), pushArgs(types, vals, argc));
    }

    u32 hitbox(u8 id, u16 bone, s32 dmg, s32 angle, u16 kbg, u16 wbkb, u16 bkb, s16 shieldDmg,
               float size, float tripChance = 0.0f, float hitlag = 1.0f, float sdi = 1.0f,
               u32 flags = (1u << 27) | (1u << 28))
    {
        return emitHitboxOp(0x00u, id, bone, dmg, angle, kbg, wbkb, bkb, shieldDmg,
                            size, tripChance, hitlag, sdi, flags, false, 0u, 0u);
    }

    u32 specialHitbox(u8 id, u16 bone, s32 dmg, s32 angle, u16 kbg, u16 wbkb, u16 bkb, s16 shieldDmg,
                      float size, float tripChance, float hitlag, float sdi, u32 flags,
                      u16 rehitRate, u32 specialFlags)
    {
        return emitHitboxOp(0x15u, id, bone, dmg, angle, kbg, wbkb, bkb, shieldDmg,
                            size, tripChance, hitlag, sdi, flags, true, rehitRate, specialFlags);
    }
};

static u32 makeSpecialFlags(bool shieldable)
{
    return shieldable ? (1u << 22) : 0u;
}

static u32 makeBaseFlags(bool clank, bool rebound, u8 effect)
{
    u32 f = static_cast<u32>(effect & 0x1Fu);
    if (clank)
    {
        f |= (1u << 27);
    }
    if (rebound)
    {
        f |= (1u << 28);
    }
    return f;
}

TEST(move_framedata, basic_startup_active_terminate_iasa)
{
    BeScript s;
    s.reset();
    u32 entry = s.curAddr();
    s.asyncWait(1.0f);
    s.hitbox(0u, 15u, 3, 361, 30u, 0u, 25u, 1, 3.5f, 0.0f, 1.0f, 1.0f, makeBaseFlags(true, true, 0u));
    s.syncWait(2.0f);
    s.terminate();
    s.asyncWait(15.0f);
    s.allowInterrupt();
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, entry, 15u, p, 0x041u));

    CHECK((p.flags & kMoveFlagValid) != 0u);
    CHECK((p.flags & kMoveFlagTruncated) == 0u);
    CHECK_EQ(0x041u, p.subactionId);
    CHECK_EQ(15u, p.totalFrames);
    CHECK_EQ(2u, p.startupFrame);
    CHECK_EQ(16u, p.iasaFrame);
    CHECK_EQ(16u, p.faf);
    CHECK_EQ(1u, p.activeSpanCount);
    CHECK_EQ(2u, p.activeSpans[0].startFrame);
    CHECK_EQ(3u, p.activeSpans[0].endFrame);
    CHECK_EQ(kMoveSpanHitbox, p.activeSpanKind[0]);

    REQUIRE(p.hitboxCount == 1u);
    CHECK_EQ(0u, p.hitboxes[0].id);
    CHECK_EQ(15u, p.hitboxes[0].bone);
    CHECK_EQ(3, p.hitboxes[0].damage);
    CHECK_EQ(361, p.hitboxes[0].angle);
    CHECK_EQ(30u, p.hitboxes[0].kbg);
    CHECK_EQ(0u, p.hitboxes[0].wbkb);
    CHECK_EQ(25u, p.hitboxes[0].bkb);
    CHECK_EQ(1, p.hitboxes[0].shieldDmg);
    CHECK_NEAR(3.5f, p.hitboxes[0].size, 0.001f);
    CHECK_NEAR(1.0f, p.hitboxes[0].hitlagMult, 0.001f);
    CHECK_NEAR(1.0f, p.hitboxes[0].sdiMult, 0.001f);
    CHECK_EQ(kMoveSetOffClank, p.hitboxes[0].setOffKind);
    CHECK_EQ(1u, p.hitboxes[0].shieldable);
    CHECK_EQ(0u, p.hitboxes[0].trippable);
    CHECK_EQ(2u, p.hitboxes[0].firstActiveFrame);
    CHECK_EQ(3u, p.hitboxes[0].lastActiveFrame);

    // 3% damage -> 4 frames shieldstun; grounded adv = 4 - (16 - 2) = -10.
    CHECK_EQ(4u, p.shieldStunFrames);
    CHECK_EQ(-10, p.groundedShieldAdv);

    // Early IASA before animation end overrides FAF while preserving totalFrames.
    s.reset();
    u32 earlyEntry = s.curAddr();
    s.asyncWait(1.0f);
    s.hitbox(0u, 15u, 3, 361, 30u, 0u, 25u, 0, 3.5f);
    s.syncWait(2.0f);
    s.terminate();
    s.asyncWait(12.0f);
    s.allowInterrupt();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, earlyEntry, 15u, p, 0x041u));
    CHECK_EQ(15u, p.totalFrames);
    CHECK_EQ(13u, p.iasaFrame);
    CHECK_EQ(13u, p.faf);
    CHECK_EQ(-7, p.groundedShieldAdv);
}

TEST(move_framedata, frame1_hitbox_and_sweetspot_replacement)
{
    // Frame-1 hitbox with no IASA (e.g. Shine).
    BeScript s;
    s.reset();
    u32 f1 = s.curAddr();
    s.hitbox(0u, 0u, 5, 361, 0u, 80u, 0u, 0, 6.0f);
    s.syncWait(1.0f);
    s.terminate();
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, f1, 10u, p));
    CHECK_EQ(1u, p.startupFrame);
    CHECK_EQ(0u, p.iasaFrame);
    CHECK_EQ(10u, p.totalFrames);
    CHECK_EQ(11u, p.faf);
    CHECK_EQ(1u, p.activeSpanCount);
    CHECK_EQ(1u, p.activeSpans[0].startFrame);
    CHECK_EQ(1u, p.activeSpans[0].endFrame);
    CHECK_EQ(80u, p.hitboxes[0].wbkb);

    // Sweetspot (12%, frames 3-6) replaced in-place by sourspot (9%, frames 7-30).
    s.reset();
    u32 nair = s.curAddr();
    s.asyncWait(2.0f);
    s.hitbox(0u, 12u, 12, 361, 100u, 0u, 20u, 0, 4.5f);
    s.syncWait(4.0f);
    s.hitbox(0u, 12u, 9, 361, 90u, 0u, 10u, 0, 4.0f);
    s.asyncWait(30.0f);
    s.terminate();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, nair, 45u, p, kMoveSubAttackAirN));

    CHECK_EQ(3u, p.startupFrame);
    CHECK_EQ(1u, p.activeSpanCount);
    CHECK_EQ(3u, p.activeSpans[0].startFrame);
    CHECK_EQ(30u, p.activeSpans[0].endFrame);
    REQUIRE(p.hitboxCount == 2u);
    CHECK_EQ(12, p.hitboxes[0].damage);
    CHECK_EQ(3u, p.hitboxes[0].firstActiveFrame);
    CHECK_EQ(6u, p.hitboxes[0].lastActiveFrame);
    CHECK_EQ(9, p.hitboxes[1].damage);
    CHECK_EQ(7u, p.hitboxes[1].firstActiveFrame);
    CHECK_EQ(30u, p.hitboxes[1].lastActiveFrame);
    // Default uses startup sweetspot (12% -> 8f stun).
    CHECK_EQ(8u, p.shieldStunFrames);
    // Recomputing for sourspot (index 1, 9% -> 7f stun) updates shieldStun.
    moveComputeShieldAdvantage(p, 1);
    CHECK_EQ(7u, p.shieldStunFrames);
}

TEST(move_framedata, multi_wave_delete_id_grabs_and_throws)
{
    BeScript s;
    s.reset();
    u32 entry = s.curAddr();
    // Wave 1: ID 0 and ID 1 spawn at frame 4; ID 0 ends at frame 5, ID 1 ends at frame 7.
    s.asyncWait(3.0f);
    s.hitbox(0u, 10u, 4, 80, 50u, 0u, 20u, 0, 3.0f);
    s.hitbox(1u, 11u, 6, 80, 50u, 0u, 20u, 0, 3.0f);
    s.syncWait(2.0f);
    s.deleteHitbox(0u);
    s.syncWait(2.0f);
    s.terminate();
    // Wave 2: ID 0 spawns at frame 12..14.
    s.asyncWait(11.0f);
    s.hitbox(0u, 10u, 8, 45, 90u, 0u, 30u, 0, 4.0f);
    s.syncWait(3.0f);
    s.terminate();
    // Grab boxes: ID 0 & ID 1 at frame 17; delete ID 0 at 18; terminate all at 20 -> [17, 19].
    s.asyncWait(16.0f);
    s.catchBox(0u);
    s.catchBox(1u);
    s.syncWait(1.0f);
    s.deleteCatch(0u);
    s.syncWait(2.0f);
    s.terminateCatch();
    // Throw release at frame 23.
    s.asyncWait(22.0f);
    s.throwRelease();
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, entry, 28u, p));

    CHECK_EQ(4u, p.startupFrame);
    REQUIRE(p.activeSpanCount == 4u);
    CHECK_EQ(4u, p.activeSpans[0].startFrame);
    CHECK_EQ(7u, p.activeSpans[0].endFrame);
    CHECK_EQ(kMoveSpanHitbox, p.activeSpanKind[0]);

    CHECK_EQ(12u, p.activeSpans[1].startFrame);
    CHECK_EQ(14u, p.activeSpans[1].endFrame);
    CHECK_EQ(kMoveSpanHitbox, p.activeSpanKind[1]);

    CHECK_EQ(17u, p.activeSpans[2].startFrame);
    CHECK_EQ(19u, p.activeSpans[2].endFrame);
    CHECK_EQ(kMoveSpanGrab, p.activeSpanKind[2]);

    CHECK_EQ(23u, p.activeSpans[3].startFrame);
    CHECK_EQ(23u, p.activeSpans[3].endFrame);
    CHECK_EQ(kMoveSpanThrow, p.activeSpanKind[3]);
    CHECK_EQ(23u, p.throwFrame);
    CHECK((p.flags & kMoveFlagHasThrow) != 0u);

    REQUIRE(p.hitboxCount == 3u);
    CHECK_EQ(4u, p.hitboxes[0].firstActiveFrame);
    CHECK_EQ(5u, p.hitboxes[0].lastActiveFrame);
    CHECK_EQ(4u, p.hitboxes[1].firstActiveFrame);
    CHECK_EQ(7u, p.hitboxes[1].lastActiveFrame);
    CHECK_EQ(12u, p.hitboxes[2].firstActiveFrame);
    CHECK_EQ(14u, p.hitboxes[2].lastActiveFrame);
}

TEST(move_framedata, fsm_2x_halfx_multiply_and_wait_chaining)
{
    BeScript s;
    MoveBeBuffer mem;
    MoveProfile p;

    // 2.0x FSM on 20-frame anim -> 10 effective frames, AsyncWait(4) lands on frame 3.
    s.reset();
    u32 fast = s.curAddr();
    s.fsm(2.0f);
    s.asyncWait(4.0f);
    s.hitbox(0u, 8u, 10, 45, 80u, 0u, 30u, 0, 4.0f);
    s.syncWait(4.0f);
    s.terminate();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, fast, 20u, p));
    CHECK((p.flags & kMoveFlagHasFsm) != 0u);
    CHECK_EQ(10u, p.totalFrames);
    CHECK_EQ(11u, p.faf);
    CHECK_EQ(3u, p.startupFrame);
    CHECK_EQ(1u, p.activeSpanCount);
    CHECK_EQ(3u, p.activeSpans[0].startFrame);
    CHECK_EQ(4u, p.activeSpans[0].endFrame);

    // 0.5x FSM on 10-frame anim -> 20 effective frames, AsyncWait(2) lands on frame 5.
    s.reset();
    u32 slow = s.curAddr();
    s.fsm(0.5f);
    s.asyncWait(2.0f);
    s.hitbox(0u, 8u, 10, 45, 80u, 0u, 30u, 0, 4.0f);
    s.syncWait(1.0f);
    s.terminate();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, slow, 10u, p));
    CHECK_EQ(20u, p.totalFrames);
    CHECK_EQ(21u, p.faf);
    CHECK_EQ(5u, p.startupFrame);
    CHECK_EQ(5u, p.activeSpans[0].startFrame);
    CHECK_EQ(6u, p.activeSpans[0].endFrame);

    // Chained overshoot + P+ 2-arg multiply FSM:
    // rate=2.0 -> AsyncWait(3) overshoots to clock=4 on frame 3;
    // SyncWait(2) targets waitUntil=5 -> only 1 tick to frame 4 (clock=6);
    // then fsmMul(0.5) drops rate to 1.0 -> animLength=10 finishes in 4 more frames (total=7).
    s.reset();
    u32 chain = s.curAddr();
    s.fsm(2.0f);
    s.asyncWait(3.0f);
    s.hitbox(0u, 8u, 8, 45, 80u, 0u, 20u, 0, 3.0f);
    s.syncWait(2.0f);
    s.terminate();
    s.fsmMul(0.5f);
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, chain, 10u, p));
    CHECK_EQ(3u, p.startupFrame);
    CHECK_EQ(3u, p.activeSpans[0].startFrame);
    CHECK_EQ(3u, p.activeSpans[0].endFrame);
    CHECK_EQ(7u, p.totalFrames);
    CHECK_EQ(8u, p.faf);
}

TEST(move_framedata, dynamic_damage_mutators_change_add_multiply)
{
    BeScript s;
    s.reset();
    u32 entry = s.curAddr();
    s.asyncWait(2.0f);
    s.hitbox(0u, 10u, 10, 361, 80u, 0u, 20u, 0, 4.0f);
    s.hitbox(1u, 11u, 6, 361, 80u, 0u, 20u, 0, 3.5f);
    s.syncWait(1.0f);
    s.changeDmg(0u, 14); // ID 0: 10 -> 14
    s.addDmg(1u, 5);     // ID 1: 6 -> 11
    s.addDmg(0u, -2);    // ID 0: 14 -> 12
    s.syncWait(1.0f);
    s.mulDmg(1.5f);      // ID 0: 12*1.5 = 18; ID 1: 11*1.5 = 16.5 -> 17
    s.syncWait(1.0f);
    s.hitbox(2u, 12u, 8, 361, 80u, 0u, 20u, 0, 3.0f); // spawned under 1.5x -> 12
    s.syncWait(2.0f);
    s.terminate();
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, entry, 15u, p));

    REQUIRE(p.hitboxCount == 3u);
    CHECK_EQ(18, p.hitboxes[0].damage);
    CHECK_EQ(17, p.hitboxes[1].damage);
    CHECK_EQ(12, p.hitboxes[2].damage);
    // Shieldstun computed from mutated startup damage 18% -> floor((18+4.45)/2.235)+1 = 11.
    CHECK_EQ(11u, p.shieldStunFrames);
}

TEST(move_framedata, extended_hitbox_flags_and_collateral_opcodes)
{
    BeScript s;
    s.reset();
    u32 entry = s.curAddr();
    s.asyncWait(4.0f);
    // 0x06:15 transcendent (setOff=0), unblockable (shieldable=0), rehitRate=4, tripChance=0.25.
    s.specialHitbox(0u, 20u, 14, 270, 90u, 0u, 30u, 5, 5.0f, 0.25f, 1.25f, 0.75f,
                    makeBaseFlags(false, false, 0u), 4u, makeSpecialFlags(false));
    s.syncWait(5.0f);
    s.terminate();
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, entry, 20u, p));
    REQUIRE(p.hitboxCount == 1u);
    CHECK_EQ(kMoveSetOffTranscendent, p.hitboxes[0].setOffKind);
    CHECK_EQ(0u, p.hitboxes[0].shieldable);
    CHECK_EQ(1u, p.hitboxes[0].trippable);
    CHECK_EQ(4u, p.hitboxes[0].rehitRate);
    CHECK_EQ(5, p.hitboxes[0].shieldDmg);
    CHECK_NEAR(1.25f, p.hitboxes[0].hitlagMult, 0.001f);
    CHECK_NEAR(0.75f, p.hitboxes[0].sdiMult, 0.001f);
    // Unblockable hitbox yields 0 shieldstun.
    CHECK_EQ(0u, p.shieldStunFrames);
    CHECK_EQ(0, p.groundedShieldAdv);

    // Thru (setOff=2), blockable (shieldable=1), Slip effect (8) -> trippable=1,
    // plus collateral opcodes 0x06:2B (13 args) and 0x06:2C (15 args).
    s.reset();
    u32 e2 = s.curAddr();
    s.asyncWait(2.0f);
    s.specialHitbox(0u, 7u, 10, 80, 70u, 0u, 15u, -2, 4.0f, 0.0f, 1.0f, 1.0f,
                    makeBaseFlags(true, false, 8u), 2u, makeSpecialFlags(true));
    s.emitHitboxOp(0x2Bu, 1u, 8u, 7, 45, 60u, 0u, 10u, 0, 3.0f, 0.0f, 1.0f, 1.0f,
                   makeBaseFlags(true, true, 0u), false, 0u, 0u);
    s.emitHitboxOp(0x2Cu, 2u, 9u, 9, 55, 65u, 0u, 12u, 3, 3.5f, 0.0f, 1.0f, 1.0f,
                   makeBaseFlags(false, false, 0u), true, 6u, makeSpecialFlags(true));
    s.syncWait(3.0f);
    s.terminate();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, e2, 16u, p));
    REQUIRE(p.hitboxCount == 3u);
    CHECK_EQ(kMoveSetOffThru, p.hitboxes[0].setOffKind);
    CHECK_EQ(1u, p.hitboxes[0].shieldable);
    CHECK_EQ(1u, p.hitboxes[0].trippable);
    CHECK_EQ(-2, p.hitboxes[0].shieldDmg);
    CHECK_EQ(2u, p.hitboxes[0].rehitRate);
    CHECK_EQ(kMoveSetOffClank, p.hitboxes[1].setOffKind);
    CHECK_EQ(1u, p.hitboxes[1].shieldable);
    CHECK_EQ(kMoveSetOffTranscendent, p.hitboxes[2].setOffKind);
    CHECK_EQ(6u, p.hitboxes[2].rehitRate);
    CHECK_EQ(7u, p.shieldStunFrames); // 10% strongest at startup -> 7f stun.
}

TEST(move_framedata, early_and_late_autocancel_and_conditionals)
{
    BeScript s;
    s.reset();
    u32 entry = s.curAddr();
    // Unrelated RA-Bit[16] on frame 2 must not trigger auto-cancel.
    s.asyncWait(1.0f);
    s.bitSet(0x22000010u);
    // RA-Bit[30] set at frame 4 -> early auto-cancel is frames 1..3.
    s.asyncWait(3.0f);
    s.bitSet(kMoveVarRaBit30);
    s.asyncWait(5.0f);
    // Conditional branch: take If body, skip Else body so its SyncWait is not double-counted.
    s.ifCmd();
    s.hitbox(0u, 14u, 12, 361, 100u, 0u, 20u, 0, 4.0f);
    s.syncWait(3.0f);
    s.elseCmd();
    s.hitbox(0u, 14u, 99, 361, 100u, 0u, 20u, 0, 4.0f);
    s.syncWait(20.0f);
    s.endIf();
    s.terminate();
    // RA-Bit[30] cleared at frame 33 -> late auto-cancel starts on frame 33.
    s.asyncWait(32.0f);
    s.bitClear(kMoveVarRaBit30);
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, entry, 45u, p, kMoveSubAttackAirN));

    CHECK((p.flags & kMoveFlagHasConditional) != 0u);
    CHECK_EQ(3u, p.earlyAutoCancelEnd);
    CHECK_EQ(33u, p.lateAutoCancelStart);
    CHECK_EQ(6u, p.startupFrame);
    CHECK_EQ(6u, p.activeSpans[0].startFrame);
    CHECK_EQ(8u, p.activeSpans[0].endFrame);
    CHECK_EQ(1u, p.hitboxCount);
    CHECK_EQ(12, p.hitboxes[0].damage);

    // RA-Bit[30] set immediately on frame 1 -> no early auto-cancel (0), late AC still tracked.
    s.reset();
    u32 noEarly = s.curAddr();
    s.bitSet(kMoveVarRaBit30);
    s.asyncWait(19.0f);
    s.bitClear(kMoveVarRaBit30);
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, noEarly, 30u, p));
    CHECK_EQ(0u, p.earlyAutoCancelEnd);
    CHECK_EQ(20u, p.lateAutoCancelStart);
}

TEST(move_framedata, armor_and_body_intangibility)
{
    BeScript s;
    MoveBeBuffer mem;
    MoveProfile p;

    // Super armor frames 5..12 + whole-body invincibility 1..3 + intangibility 4..8.
    s.reset();
    u32 e1 = s.curAddr();
    s.bodyState(kMoveBodyInvincible);
    s.asyncWait(3.0f);
    s.bodyState(kMoveBodyIntangible);
    s.asyncWait(4.0f);
    s.armor(kMoveArmorSuper, 0.0f);
    s.asyncWait(8.0f);
    s.bodyState(kMoveBodyNormal);
    s.asyncWait(12.0f);
    s.armor(kMoveArmorNone, 0.0f);
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, e1, 25u, p));

    CHECK_EQ(kMoveArmorSuper, p.armorType);
    CHECK_EQ(5u, p.armorStart);
    CHECK_EQ(12u, p.armorEnd);
    CHECK_NEAR(0.0f, p.armorThreshold, 0.001f);
    REQUIRE(p.intangibleCount == 2u);
    CHECK_EQ(1u, p.intangibleWindows[0].startFrame);
    CHECK_EQ(3u, p.intangibleWindows[0].endFrame);
    CHECK_EQ(kMoveBodyInvincible, p.intangibleKind[0]);
    CHECK_EQ(4u, p.intangibleWindows[1].startFrame);
    CHECK_EQ(8u, p.intangibleWindows[1].endFrame);
    CHECK_EQ(kMoveBodyIntangible, p.intangibleKind[1]);

    // Heavy KB armor (threshold 50.0) + per-bone intangibility (0x06:08 + 0x06:06).
    s.reset();
    u32 e2 = s.curAddr();
    s.asyncWait(2.0f);
    s.armor(kMoveArmorHeavyKb, 50.0f);
    s.asyncWait(5.0f);
    s.boneState(20u, kMoveBodyIntangible);
    s.boneState(21u, kMoveBodyIntangible);
    s.asyncWait(9.0f);
    s.armor(kMoveArmorNone, 0.0f);
    s.asyncWait(10.0f);
    s.undoBoneState();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, e2, 20u, p));
    CHECK_EQ(kMoveArmorHeavyKb, p.armorType);
    CHECK_EQ(3u, p.armorStart);
    CHECK_EQ(9u, p.armorEnd);
    CHECK_NEAR(50.0f, p.armorThreshold, 0.001f);
    CHECK((p.flags & kMoveFlagPartialBody) != 0u);
    REQUIRE(p.intangibleCount == 1u);
    CHECK_EQ(6u, p.intangibleWindows[0].startFrame);
    CHECK_EQ(10u, p.intangibleWindows[0].endFrame);

    // Unclosed Heavy Damage armor closes at totalFrames.
    s.reset();
    u32 e3 = s.curAddr();
    s.asyncWait(3.0f);
    s.armor(kMoveArmorHeavyDmg, 12.5f);
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, e3, 18u, p));
    CHECK_EQ(kMoveArmorHeavyDmg, p.armorType);
    CHECK_EQ(4u, p.armorStart);
    CHECK_EQ(18u, p.armorEnd);
    CHECK_NEAR(12.5f, p.armorThreshold, 0.001f);
}

TEST(move_framedata, aerial_landing_lag_fsm_lcancel_and_shield_adv)
{
    BeScript s;
    s.reset();
    // Aerial move: 12% hitbox on frame 4..10 (shieldStun = 8), animLength = 40.
    u32 aerial = s.curAddr();
    s.asyncWait(3.0f);
    s.hitbox(0u, 12u, 12, 361, 100u, 0u, 20u, 0, 4.5f);
    s.syncWait(7.0f);
    s.terminate();
    s.end();

    // LandingAir* script A: 2.0x FSM on 30-frame anim -> 15f raw, 7f L-cancel.
    u32 landFast = s.curAddr();
    s.fsm(2.0f);
    s.end();

    // LandingAir* script B: 0.5x FSM on 10-frame anim -> 20f raw, 10f L-cancel.
    u32 landSlow = s.curAddr();
    s.fsm(0.5f);
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, aerial, 40u, p, kMoveSubAttackAirN));
    CHECK_EQ(8u, p.shieldStunFrames);
    // Grounded adv (for completeness): 8 - (41 - 4) = -29.
    CHECK_EQ(-29, p.groundedShieldAdv);

    // Case A: 2x FSM on LandingAir* (30f -> 15f raw, floor(15/2)=7f L-cancel, aerial adv = 8 - (7+1) = 0).
    moveComputeLandingLag(p, moveReadBeU32, &mem, landFast, 30u, 0u);
    CHECK_EQ(15u, p.rawLandingLag);
    CHECK_EQ(7u, p.lCancelLandingLag);
    CHECK_EQ(0, p.aerialShieldAdv);

    // Case B: 0.5x FSM on LandingAir* (10f -> 20f raw, 10f L-cancel, aerial adv = 8 - (10+1) = -3).
    moveComputeLandingLag(p, moveReadBeU32, &mem, landSlow, 10u, 0u);
    CHECK_EQ(20u, p.rawLandingLag);
    CHECK_EQ(10u, p.lCancelLandingLag);
    CHECK_EQ(-3, p.aerialShieldAdv);

    // Case C: ftParam lag override (9f on 30f anim, null script) -> 9f raw, 4f L-cancel, aerial adv = 8 - 5 = +3.
    moveComputeLandingLag(p, moveReadBeU32, &mem, 0u, 30u, 9u);
    CHECK_EQ(9u, p.rawLandingLag);
    CHECK_EQ(4u, p.lCancelLandingLag);
    CHECK_EQ(3, p.aerialShieldAdv);

    // Case D: ftParam lag only (no landing anim length) -> 7f raw, 3f L-cancel, aerial adv = 8 - 4 = +4.
    moveComputeLandingLag(p, NULL, NULL, 0u, 0u, 7u);
    CHECK_EQ(7u, p.rawLandingLag);
    CHECK_EQ(3u, p.lCancelLandingLag);
    CHECK_EQ(4, p.aerialShieldAdv);
}

TEST(move_framedata, subroutines_and_loops_with_break)
{
    BeScript s;
    s.reset();

    // Inner helper subB: spawn 4% hitbox for 1 frame, then return.
    u32 subB = s.curAddr();
    s.hitbox(0u, 5u, 4, 361, 40u, 0u, 10u, 0, 3.0f);
    s.syncWait(1.0f);
    s.terminate();
    s.ret();

    // Outer helper subA: wait 2 frames, call subB, wait 2 frames, call subB again.
    u32 subA = s.curAddr();
    s.syncWait(2.0f);
    s.subroutine(subB);
    s.syncWait(2.0f);
    s.subroutine(subB);
    s.ret();

    // Main: call subA (hits at frames 3 and 6), then loop 3 times with 1f active + 2f gap (frames 8, 11, 14).
    u32 mainEntry = s.curAddr();
    s.subroutine(subA);
    s.syncWait(1.0f);
    s.setLoop(3);
    s.hitbox(0u, 6u, 2, 361, 20u, 0u, 10u, 0, 2.5f);
    s.syncWait(1.0f);
    s.terminate();
    s.syncWait(2.0f);
    s.execLoop();
    s.end();

    MoveBeBuffer mem = s.view();
    MoveProfile p;
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, mainEntry, 20u, p));
    CHECK((p.flags & kMoveFlagTruncated) == 0u);
    REQUIRE(p.activeSpanCount == 5u);
    CHECK_EQ(3u, p.activeSpans[0].startFrame);
    CHECK_EQ(3u, p.activeSpans[0].endFrame);
    CHECK_EQ(6u, p.activeSpans[1].startFrame);
    CHECK_EQ(6u, p.activeSpans[1].endFrame);
    CHECK_EQ(8u, p.activeSpans[2].startFrame);
    CHECK_EQ(8u, p.activeSpans[2].endFrame);
    CHECK_EQ(11u, p.activeSpans[3].startFrame);
    CHECK_EQ(11u, p.activeSpans[3].endFrame);
    CHECK_EQ(14u, p.activeSpans[4].startFrame);
    CHECK_EQ(14u, p.activeSpans[4].endFrame);

    // Loop break (0x00:06) exits loop after first iteration instead of running 10 times.
    s.reset();
    u32 brkEntry = s.curAddr();
    s.setLoop(10);
    s.hitbox(0u, 6u, 5, 361, 40u, 0u, 20u, 0, 3.0f);
    s.syncWait(1.0f);
    s.terminate();
    s.loopBreak();
    s.execLoop();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, brkEntry, 10u, p));
    CHECK_EQ(1u, p.activeSpanCount);
    CHECK_EQ(1u, p.activeSpans[0].startFrame);
    CHECK_EQ(1u, p.activeSpans[0].endFrame);
}

TEST(move_framedata, hostile_cycles_recursion_and_step_cap)
{
    BeScript s;
    MoveBeBuffer mem;
    MoveProfile p;

    // 1. Two-node Goto cycle A -> B -> A.
    s.reset();
    u32 gotoArgA = 0u;
    u32 nodeA = s.curAddr();
    s.gotoAddr(0u, &gotoArgA);
    u32 nodeB = s.curAddr();
    s.gotoAddr(nodeA);
    s.patchArgVal(gotoArgA, 0u, nodeB);
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, nodeA, 15u, p));
    CHECK((p.flags & kMoveFlagTruncated) != 0u);
    CHECK(p.cmdStepsUsed <= kMoveMaxCmdSteps);

    // 2. Direct self-recursive Subroutine.
    s.reset();
    u32 subSelf = s.curAddr();
    s.subroutine(subSelf);
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, subSelf, 15u, p));
    CHECK((p.flags & kMoveFlagTruncated) != 0u);
    CHECK(p.cmdStepsUsed <= kMoveMaxCmdSteps);

    // 3. Call depth exceeding kMoveMaxCallDepth (5 nested subroutines).
    s.reset();
    u32 sub5 = s.curAddr();
    s.hitbox(0u, 1u, 99, 45, 50u, 0u, 10u, 0, 3.0f);
    s.ret();
    u32 sub4 = s.curAddr(); s.subroutine(sub5); s.ret();
    u32 sub3 = s.curAddr(); s.subroutine(sub4); s.ret();
    u32 sub2 = s.curAddr(); s.subroutine(sub3); s.ret();
    u32 sub1 = s.curAddr(); s.subroutine(sub2); s.ret();
    u32 deepMain = s.curAddr();
    s.subroutine(sub1);
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, deepMain, 10u, p));
    CHECK((p.flags & kMoveFlagTruncated) != 0u);
    // sub5 at depth 5 was skipped safely.
    CHECK_EQ(0u, p.hitboxCount);

    // 4. Huge loop (1000 iterations) hits kMoveMaxCmdSteps cleanly without hanging.
    s.reset();
    u32 bigLoop = s.curAddr();
    s.setLoop(1000);
    s.emit0(0x0Au, 0x00u); // harmless unknown nop command
    s.execLoop();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, bigLoop, 10u, p));
    CHECK((p.flags & kMoveFlagTruncated) != 0u);
    CHECK_EQ(kMoveMaxCmdSteps, p.cmdStepsUsed);

    // 5. Negative/infinite SetLoop(-1) is bounded and flagged truncated.
    s.reset();
    u32 infLoop = s.curAddr();
    s.setLoop(-1);
    s.emit0(0x0Au, 0x00u);
    s.execLoop();
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, infLoop, 10u, p));
    CHECK((p.flags & kMoveFlagTruncated) != 0u);
    CHECK(p.cmdStepsUsed < 16u);
}

TEST(move_framedata, null_oob_misaligned_and_overflow_safety)
{
    BeScript s;
    s.reset();
    MoveBeBuffer mem = s.view();
    MoveProfile p;

    // Invalid reader callback with non-zero script address fails cleanly.
    CHECK(!moveDecodeSubaction(NULL, NULL, s.baseAddr, 10u, p));
    CHECK((p.flags & kMoveFlagValid) == 0u);

    // Null script + 0 animLength fails cleanly; null script + animLength > 0 succeeds as animation-only.
    CHECK(!moveDecodeSubaction(moveReadBeU32, &mem, 0u, 0u, p));
    CHECK(moveDecodeSubaction(moveReadBeU32, &mem, 0u, 12u, p));
    CHECK_EQ(12u, p.totalFrames);
    CHECK_EQ(13u, p.faf);

    // Out-of-bounds and misaligned script addresses fail cleanly.
    CHECK(!moveDecodeSubaction(moveReadBeU32, &mem, 0x91000000u, 10u, p));
    CHECK(!moveDecodeSubaction(moveReadBeU32, &mem, s.baseAddr + 2u, 10u, p));

    // Valid command header pointing at an OOB argument table does not crash.
    s.reset();
    u32 badArgScript = s.curAddr();
    s.emitRaw(0x06u, 0x00u, 13u, 0x99990000u);
    s.emitRaw(0x00u, 0x07u, 1u, 0x99990000u); // Subroutine with OOB argPtr
    s.emitRaw(0x00u, 0x09u, 1u, 0x99990000u); // Goto with OOB argPtr terminates cleanly
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, badArgScript, 10u, p));
    CHECK((p.flags & kMoveFlagTruncated) != 0u);
    CHECK_EQ(0u, p.hitboxCount);

    // Overflow past kMoveMaxHitboxes (8) and kMoveMaxActiveSpans (8) sets overflow flags cleanly.
    s.reset();
    u32 ovf = s.curAddr();
    for (int i = 0; i < 10; i++)
    {
        s.hitbox(static_cast<u8>(i & 3), 5u, 2 + i, 361, 30u, 0u, 10u, 0, 3.0f);
        s.syncWait(1.0f);
        s.terminate();
        s.syncWait(1.0f);
    }
    s.end();
    mem = s.view();
    REQUIRE(moveDecodeSubaction(moveReadBeU32, &mem, ovf, 30u, p));
    CHECK_EQ(kMoveMaxHitboxes, p.hitboxCount);
    CHECK_EQ(kMoveMaxActiveSpans, p.activeSpanCount);
    CHECK((p.flags & kMoveFlagHitboxOverflow) != 0u);
    CHECK((p.flags & kMoveFlagSpanOverflow) != 0u);
}

TEST(move_framedata, shieldstun_formula_matches_pplus_float)
{
    CHECK_EQ(0u, moveComputeShieldStun(0));
    CHECK_EQ(0u, moveComputeShieldStun(-5));
    CHECK_EQ(4u, moveComputeShieldStun(3));
    CHECK_EQ(7u, moveComputeShieldStun(10));
    CHECK_EQ(8u, moveComputeShieldStun(12));
    CHECK_EQ(9u, moveComputeShieldStun(15));

    for (int dmg = 1; dmg <= 200; dmg++)
    {
        float raw = (static_cast<float>(dmg) + 4.45f) * 0.4474273f + 2.0f;
        int expected = static_cast<int>(raw) - 1;
        CHECK_EQ(expected, static_cast<int>(moveComputeShieldStun(dmg)));
    }
}
}
