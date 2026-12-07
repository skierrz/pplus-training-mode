#pragma once

#include <string.h>
#include <types.h>

#include "shared/math_util.h"

// Pure C++03, zero-Brawl-header, zero-heap-allocation static AnimCmd subaction
// simulator for Project+ v3.2.1. Walks any subaction's SubactionMain bytecode
// from frame 0 to animLength without executing the move and produces a complete
// MoveProfile (startup, multi-wave active spans, full hitbox payloads with
// dynamic damage mutators, IASA/FAF, early/late auto-cancel via RA-Bit[30],
// intangibility/invincibility, super/heavy armor, landing lag, L-cancel lag,
// and theoretical on-shield frame advantage).
namespace tm {
namespace extra {
    enum {
        kMoveMaxActiveSpans = 8,
        kMoveMaxHitboxes = 8,
        kMoveMaxIntangible = 4,
        kMoveMaxCmdSteps = 512,
        kMoveMaxCallDepth = 4,
        kMoveMaxLoopDepth = 4,
        kMoveMaxGotoVisited = 8,
        kMoveMaxFrames = 600,
        kMoveScalarScale = 60000,
        kMoveFixedEps = 60, // 0.001 frame tolerance in 60000-scaled units

        // AnimCmd argument types (acAnimCmdArgument::type).
        kMoveArgInt = 0u,
        kMoveArgScalar = 1u,
        kMoveArgPtr = 2u,
        kMoveArgBool = 3u,
        kMoveArgFile = 4u,
        kMoveArgVar = 5u,
        kMoveArgReq = 6u,

        // RA-Bit[30]: aerial landing-lag / auto-cancel flag (body.cpp).
        kMoveVarRaBit30 = 0x2200001Eu,

        // Super / Heavy Armor states (0x1E:00 arg[0]).
        kMoveArmorNone = 0u,
        kMoveArmorSuper = 1u,
        kMoveArmorHeavyKb = 2u,
        kMoveArmorHeavyDmg = 3u,

        // Hitbox SetOffKind (soCollisionAttackData::SetOffKind).
        kMoveSetOffTranscendent = 0u,
        kMoveSetOffThru = 2u,
        kMoveSetOffClank = 3u,

        // Body collision states (0x06:05 arg[0]).
        kMoveBodyNormal = 0u,
        kMoveBodyInvincible = 1u,
        kMoveBodyIntangible = 2u,

        // Active span kinds.
        kMoveSpanHitbox = 0u,
        kMoveSpanGrab = 1u,
        kMoveSpanThrow = 2u,

        // MoveProfile::flags bitmask.
        kMoveFlagValid = 0x0001u,
        kMoveFlagTruncated = 0x0002u,
        kMoveFlagHasFsm = 0x0004u,
        kMoveFlagHasConditional = 0x0008u,
        kMoveFlagPartialBody = 0x0010u,
        kMoveFlagHasThrow = 0x0020u,
        kMoveFlagHitboxOverflow = 0x0040u,
        kMoveFlagSpanOverflow = 0x0080u,

        // Standard Brawl/P+ aerial subaction indices and ftParam lag ids.
        kMoveSubAttackAirN = 0x062u,
        kMoveSubAttackAirLw = 0x066u,
        kMoveSubLandingAirOffset = 5u,
        kMoveParamLandingAirN = 2977u
    };

    // Pure 32-bit word reader callback for big-endian Wii RAM or host test
    // buffers. Must return false on unaligned, null, or out-of-bounds reads.
    typedef bool (*MoveReadU32Fn)(const void* ctx, u32 addr, u32& out);

    // Big-endian byte buffer context for host tests and offline binary decoding.
    struct MoveBeBuffer {
        const u8* data;
        u32 size;
        u32 baseAddr;
    };

    inline bool moveReadBeU32(const void* ctx, u32 addr, u32& out)
    {
        const MoveBeBuffer* buf = static_cast<const MoveBeBuffer*>(ctx);
        if (buf == NULL || buf->data == NULL || (addr & 3u) != 0u || addr < buf->baseAddr)
        {
            return false;
        }
        u32 off = addr - buf->baseAddr;
        if (off > buf->size || buf->size - off < 4u)
        {
            return false;
        }
        out = math::be32(buf->data + off);
        return true;
    }

    struct MoveHitboxInfo {
        u8 id;
        u8 setOffKind; // 0 = transcendent, 2 = thru, 3 = clank
        u8 shieldable; // 1 = blockable, 0 = unblockable
        u8 trippable;  // 1 if tripChance > 0 or Slip effect (8)
        u16 bone;
        s16 damage;
        s16 angle;
        u16 kbg;
        u16 wbkb;
        u16 bkb;
        s16 shieldDmg;
        u16 rehitRate;
        u16 firstActiveFrame; // 1-indexed inclusive
        u16 lastActiveFrame;  // 1-indexed inclusive
        float size;
        float hitlagMult;
        float sdiMult;
    };

    struct MoveWindow {
        u16 startFrame; // 1-indexed inclusive
        u16 endFrame;   // 1-indexed inclusive
    };

    struct MoveProfile {
        u16 flags;
        u16 subactionId;
        u16 totalFrames;
        u16 iasaFrame;           // 1-indexed IASA frame (0 if none)
        u16 faf;                 // 1-indexed first actionable frame
        u16 startupFrame;        // earliest 1-indexed hitbox/grab/throw (0 if none)
        u16 earlyAutoCancelEnd;  // last 1-indexed frame of early auto-cancel (0 if none)
        u16 lateAutoCancelStart; // first 1-indexed frame of late auto-cancel (0 if none)
        u16 armorStart;          // 1-indexed armor start (0 if none)
        u16 armorEnd;            // 1-indexed armor end (0 if none)
        u8 armorType;            // kMoveArmor*
        u8 activeSpanCount;
        u8 hitboxCount;
        u8 intangibleCount;
        u8 rawLandingLag;
        u8 lCancelLandingLag; // floor(rawLandingLag / 2)
        u8 shieldStunFrames;
        u8 activeSpanKind[kMoveMaxActiveSpans];
        u8 intangibleKind[kMoveMaxIntangible];
        u8 pad0;
        s16 groundedShieldAdv; // shieldStun - (faf - startup)
        s16 aerialShieldAdv;   // shieldStun - (lCancelLandingLag + 1)
        float armorThreshold;
        u16 cmdStepsUsed;
        u16 throwFrame; // 1-indexed throw release frame (0 if none)
        MoveWindow activeSpans[kMoveMaxActiveSpans];
        MoveWindow intangibleWindows[kMoveMaxIntangible];
        MoveHitboxInfo hitboxes[kMoveMaxHitboxes];
    };

    // Compact internal simulation state shared across helper calls.
    struct MoveSimState {
        MoveReadU32Fn readU32;
        const void* ctx;
        MoveProfile* profile; // NULL in duration-only LandingAir* mode
        u32 curArgPtr;
        u32 curArgc;
        u32 activeHitMask;
        u32 activeCatchMask;
        s32 powerMulFixed; // 60000 = 1.0x
        s16 hitboxRawDmg[kMoveMaxHitboxes];
        u16 curFrame;
        u8 hitboxActiveMask;
        s8 hitSpanOpen;
        s8 catchSpanOpen;
        s8 bodyWinOpen;
        u8 bodyState;
        u8 bodyFromBone;
        u8 hadEvent;
    };

    inline float moveScalarToFloat(s32 raw)
    {
        return static_cast<float>(raw) / 60000.0f;
    }

    inline s16 moveClampS16(s32 v)
    {
        return v < -32768 ? static_cast<s16>(-32768) : (v > 32767 ? static_cast<s16>(32767) : static_cast<s16>(v));
    }

    // Exact P+ v3.2.1 shieldstun frames (GuardDamage 0x808753FC hook initializes
    // RA-Basic[5] = floor((damage + 4.45) * 0.4474273 + 2.0), minus 1 step-0
    // entry decrement = floor((damage + 4.45) / 2.235) + 1 for damage > 0;
    // verified zero mismatches vs IEEE-754 float across damage 1..200).
    inline u8 moveComputeShieldStun(s32 damage)
    {
        if (damage <= 0)
        {
            return 0u;
        }
        if (damage >= 600)
        {
            return 255u;
        }
        s32 eff = (2 * (damage * 100 + 445)) / 447 + 1;
        return eff > 255 ? static_cast<u8>(255u) : static_cast<u8>(eff);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    inline s16 moveApplyDamageMul(s32 rawDmg, s32 mulFixed)
    {
        if (mulFixed == kMoveScalarScale)
        {
            return moveClampS16(rawDmg);
        }
        s32 d = math::clampi(rawDmg, -1500, 1500);
        s32 m = math::clampi(mulFixed, 0, 1200000);
        s32 prod = d * m;
        return moveClampS16((prod >= 0 ? (prod + 30000) : (prod - 30000)) / kMoveScalarScale);
    }

    inline s32 moveMulFixed(s32 a, s32 b)
    {
        s32 ca = math::clampi(a, 600, 3840000);
        s32 cb = math::clampi(b, 600, 3840000);
        s32 qa = ca / kMoveScalarScale;
        s32 ra = ca % kMoveScalarScale;
        s32 qb = cb / kMoveScalarScale;
        s32 rb = cb % kMoveScalarScale;
        return math::clampi(qa * cb + ra * qb + ((ra / 10) * (rb / 10) + 300) / 600, 600, 3840000);
    }

    static inline s32 moveClampTimerFixed(s32 v)
    {
        static const s32 kMaxFixed = kMoveMaxFrames * kMoveScalarScale;
        return math::clampi(v, 0, kMaxFixed);
    }

    inline bool moveHasAddr(const u32* arr, int count, u32 val)
    {
        for (int i = 0; i < count; i++)
        {
            if (arr[i] == val)
            {
                return true;
            }
        }
        return false;
    }

    inline bool moveReadCmd(const MoveSimState& st, u32 pc, u32& head, u32& argPtr)
    {
        if (st.readU32 == NULL || pc == 0u || (pc & 3u) != 0u || pc > 0xFFFFFFF8u)
        {
            return false;
        }
        return st.readU32(st.ctx, pc, head) && st.readU32(st.ctx, pc + 4u, argPtr);
    }

    // Reads argument `idx`; when `expectedType != 0xFFu`, requires matching type.
    inline bool moveReadArg(const MoveSimState& st, u32 idx, u32 expectedType, u32& data)
    {
        if (st.readU32 == NULL || st.curArgPtr == 0u || (st.curArgPtr & 3u) != 0u || idx >= st.curArgc)
        {
            return false;
        }
        u32 off = idx * 8u;
        if (st.curArgPtr > 0xFFFFFFF8u - off)
        {
            return false;
        }
        u32 type = 0u;
        if (!st.readU32(st.ctx, st.curArgPtr + off, type) || !st.readU32(st.ctx, st.curArgPtr + off + 4u, data))
        {
            return false;
        }
        return expectedType == 0xFFu || type == expectedType;
    }

    inline void moveCloseWin(MoveWindow& w, u16 endF)
    {
        w.endFrame = endF >= w.startFrame ? endF : w.startFrame;
    }

    inline s8 moveOpenSpan(MoveProfile& p, u16 f, u8 kind)
    {
        if (p.startupFrame == 0u || f < p.startupFrame)
        {
            p.startupFrame = f;
        }
        if (p.activeSpanCount >= kMoveMaxActiveSpans)
        {
            p.flags |= kMoveFlagSpanOverflow;
            return -1;
        }
        u8 idx = p.activeSpanCount++;
        p.activeSpans[idx].startFrame = f;
        p.activeSpans[idx].endFrame = f;
        p.activeSpanKind[idx] = kind;
        return static_cast<s8>(idx);
    }

    inline void moveCloseHitboxes(MoveSimState& st, int matchId, u16 endF)
    {
        MoveProfile& p = *st.profile;
        for (u8 i = 0u; i < p.hitboxCount; i++)
        {
            if (((st.hitboxActiveMask >> i) & 1u) != 0u && (matchId < 0 || static_cast<int>(p.hitboxes[i].id) == matchId))
            {
                p.hitboxes[i].lastActiveFrame =
                    endF >= p.hitboxes[i].firstActiveFrame ? endF : p.hitboxes[i].firstActiveFrame;
                st.hitboxActiveMask &= static_cast<u8>(~(1u << i));
            }
        }
    }

    inline u32 moveSkipUntil(const MoveSimState& st, u32 pc, u32 openTy, u32 closeTy, u16& steps)
    {
        int nest = 0;
        while (steps < kMoveMaxCmdSteps)
        {
            u32 head = 0u, argPtr = 0u;
            if (!moveReadCmd(st, pc, head, argPtr))
            {
                return 0u;
            }
            steps++;
            if ((head >> 24) == 0u)
            {
                u32 ty = (head >> 16) & 0xFFu;
                if (ty == 0u)
                {
                    return 0u;
                }
                if (ty == openTy)
                {
                    nest++;
                }
                else if (ty == closeTy)
                {
                    if (nest == 0)
                    {
                        return pc + 8u;
                    }
                    nest--;
                }
            }
            pc += 8u;
        }
        return 0u;
    }

    // Decodes a 13-arg (0x06:00 / 0x06:2B) or 15-arg (0x06:15 / 0x06:2C)
    // offensive collision payload directly into `out`.
    inline bool moveDecodeHitboxPayload(const MoveSimState& st, bool isSpecial, MoveHitboxInfo& out, s32& outRawDamage)
    {
        u32 need = (isSpecial && st.curArgc >= 15u) ? 15u : 13u;
        if (st.curArgc < need || st.curArgPtr == 0u)
        {
            return false;
        }
        u32 v[15];
        for (u32 i = 0u; i < need; i++)
        {
            if (!moveReadArg(st, i, 0xFFu, v[i]))
            {
                return false;
            }
        }
        memset(&out, 0, sizeof(out));
        out.id = static_cast<u8>(v[0] & 0xFFu);
        out.bone = static_cast<u16>((v[0] >> 16) & 0xFFFFu);
        outRawDamage = static_cast<s32>(v[1]);
        out.damage = moveApplyDamageMul(outRawDamage, st.powerMulFixed);
        out.angle = moveClampS16(static_cast<s32>(v[2]));
        out.kbg = static_cast<u16>(v[3] & 0xFFFFu);
        out.wbkb = static_cast<u16>((v[3] >> 16) & 0xFFFFu);
        out.bkb = static_cast<u16>(v[4] & 0xFFFFu);
        out.shieldDmg = static_cast<s16>((v[4] >> 16) & 0xFFFFu);
        out.size = moveScalarToFloat(static_cast<s32>(v[5]));
        out.hitlagMult = moveScalarToFloat(static_cast<s32>(v[10]));
        out.sdiMult = moveScalarToFloat(static_cast<s32>(v[11]));
        // Verified against P+ 3.2.1 soCollisionAttackModuleImpl (0x8074BAC0/C8):
        // arg[12] bit 27 (Clank) -> setOffKind bit 1, bit 28 (Rebound) -> bit 0.
        out.setOffKind = static_cast<u8>((((v[12] >> 27) & 1u) << 1) | ((v[12] >> 28) & 1u));
        // Standard 0x06:00 defaults shieldable = 1 (0x8074BCDC); 0x06:15 reads
        // arg[14] bit 22 (0x8074BBF0).
        out.shieldable = (need >= 15u) ? static_cast<u8>((v[14] >> 22) & 1u) : 1u;
        out.rehitRate = (need >= 15u) ? static_cast<u16>(v[13] & 0xFFFFu) : 0u;
        out.trippable = (static_cast<s32>(v[9]) > 0 || (v[12] & 0x1Fu) == 8u) ? 1u : 0u;
        out.firstActiveFrame = st.curFrame;
        out.lastActiveFrame = st.curFrame;
        return true;
    }

    inline void moveHandleGroup6(MoveSimState& st, u32 ty)
    {
        MoveProfile& p = *st.profile;
        u16 f = st.curFrame;
        u16 prevF = f > 1u ? static_cast<u16>(f - 1u) : 1u;
        u32 v0 = 0u, v1 = 0u;

        if (ty == 0x00u || ty == 0x15u || ty == 0x2Bu || ty == 0x2Cu)
        {
            u8 id = 0u;
            if (p.hitboxCount < kMoveMaxHitboxes)
            {
                u8 slot = p.hitboxCount;
                s32 rawDmg = 0;
                if (!moveDecodeHitboxPayload(st, ty == 0x15u || ty == 0x2Cu, p.hitboxes[slot], rawDmg))
                {
                    return;
                }
                id = p.hitboxes[slot].id;
                moveCloseHitboxes(st, static_cast<int>(id), prevF);
                p.hitboxCount++;
                st.hitboxRawDmg[slot] = moveClampS16(rawDmg);
                st.hitboxActiveMask |= static_cast<u8>(1u << slot);
            }
            else
            {
                if (!moveReadArg(st, 0u, 0xFFu, v0))
                {
                    return;
                }
                id = static_cast<u8>(v0 & 0xFFu);
                moveCloseHitboxes(st, static_cast<int>(id), prevF);
                p.flags |= kMoveFlagHitboxOverflow;
            }
            st.hadEvent = 1u;
            st.activeHitMask |= (1u << (id & 31u));
            if (st.hitSpanOpen < 0)
            {
                st.hitSpanOpen = moveOpenSpan(p, f, kMoveSpanHitbox);
            }
            else if (p.startupFrame == 0u || f < p.startupFrame)
            {
                p.startupFrame = f;
            }
            return;
        }
        if (ty == 0x01u || ty == 0x14u)
        {
            if (moveReadArg(st, 0u, kMoveArgInt, v0) && moveReadArg(st, 1u, kMoveArgInt, v1))
            {
                u8 id = static_cast<u8>(v0 & 0xFFu);
                s32 val = static_cast<s32>(v1);
                for (u8 i = 0u; i < p.hitboxCount; i++)
                {
                    if (((st.hitboxActiveMask >> i) & 1u) != 0u && p.hitboxes[i].id == id)
                    {
                        s32 delta = math::clampi(val, -32768, 32767);
                        s32 nextRaw = (ty == 0x01u) ? delta : (static_cast<s32>(st.hitboxRawDmg[i]) + delta);
                        st.hitboxRawDmg[i] = moveClampS16(nextRaw);
                        p.hitboxes[i].damage = moveApplyDamageMul(nextRaw, st.powerMulFixed);
                    }
                }
            }
            return;
        }
        if (ty == 0x16u)
        {
            if (moveReadArg(st, 0u, kMoveArgScalar, v0))
            {
                s32 m = static_cast<s32>(v0);
                if (m >= 0 && m <= 1200000)
                {
                    st.powerMulFixed = m;
                    for (u8 i = 0u; i < p.hitboxCount; i++)
                    {
                        if (((st.hitboxActiveMask >> i) & 1u) != 0u)
                        {
                            p.hitboxes[i].damage = moveApplyDamageMul(st.hitboxRawDmg[i], m);
                        }
                    }
                }
            }
            return;
        }
        if (ty == 0x03u || ty == 0x04u)
        {
            int matchId = -1;
            if (ty == 0x03u)
            {
                if (!moveReadArg(st, 0u, kMoveArgInt, v0))
                {
                    return;
                }
                matchId = static_cast<int>(v0 & 0xFFu);
            }
            moveCloseHitboxes(st, matchId, prevF);
            st.activeHitMask = matchId < 0 ? 0u : (st.activeHitMask & ~(1u << (matchId & 31)));
            if (st.activeHitMask == 0u && st.hitSpanOpen >= 0)
            {
                moveCloseWin(p.activeSpans[st.hitSpanOpen], prevF);
                st.hitSpanOpen = -1;
            }
            return;
        }
        if (ty == 0x0Au)
        {
            u32 id = moveReadArg(st, 0u, kMoveArgInt, v0) ? (v0 & 31u) : 0u;
            st.hadEvent = 1u;
            st.activeCatchMask |= (1u << id);
            if (st.catchSpanOpen < 0)
            {
                st.catchSpanOpen = moveOpenSpan(p, f, kMoveSpanGrab);
            }
            return;
        }
        if (ty == 0x0Cu || ty == 0x0Du)
        {
            if (ty == 0x0Cu)
            {
                if (moveReadArg(st, 0u, kMoveArgInt, v0))
                {
                    st.activeCatchMask &= ~(1u << (v0 & 31u));
                }
            }
            else
            {
                st.activeCatchMask = 0u;
            }
            if (st.activeCatchMask == 0u && st.catchSpanOpen >= 0)
            {
                moveCloseWin(p.activeSpans[st.catchSpanOpen], prevF);
                st.catchSpanOpen = -1;
            }
            return;
        }
        if (ty == 0x0Fu)
        {
            st.hadEvent = 1u;
            p.flags |= kMoveFlagHasThrow;
            if (p.throwFrame == 0u)
            {
                p.throwFrame = f;
            }
            moveOpenSpan(p, f, kMoveSpanThrow);
            return;
        }
        if (ty == 0x05u || ty == 0x08u || ty == 0x06u)
        {
            if (ty == 0x06u)
            {
                if (st.bodyWinOpen >= 0 && st.bodyFromBone != 0u)
                {
                    moveCloseWin(p.intangibleWindows[st.bodyWinOpen], prevF);
                    st.bodyWinOpen = -1;
                    st.bodyFromBone = 0u;
                }
                return;
            }
            bool isBone = (ty == 0x08u);
            if (isBone)
            {
                p.flags |= kMoveFlagPartialBody;
            }
            if (!moveReadArg(st, isBone ? 1u : 0u, kMoveArgInt, v0))
            {
                return;
            }
            u8 norm = (v0 == 0u) ? static_cast<u8>(kMoveBodyNormal)
                                 : (v0 == 1u ? static_cast<u8>(kMoveBodyInvincible)
                                             : static_cast<u8>(kMoveBodyIntangible));
            st.hadEvent = 1u;
            if (isBone && st.bodyState != kMoveBodyNormal)
            {
                return;
            }
            bool shouldClose = st.bodyWinOpen >= 0
                               && (isBone ? (norm == kMoveBodyNormal && st.bodyFromBone != 0u)
                                          : (norm != st.bodyState || st.bodyFromBone != 0u));
            if (shouldClose)
            {
                moveCloseWin(p.intangibleWindows[st.bodyWinOpen], prevF);
                st.bodyWinOpen = -1;
                if (isBone)
                {
                    st.bodyFromBone = 0u;
                }
            }
            if (!isBone)
            {
                st.bodyState = norm;
                st.bodyFromBone = 0u;
            }
            if (norm != kMoveBodyNormal && st.bodyWinOpen < 0 && p.intangibleCount < kMoveMaxIntangible)
            {
                u8 wIdx = p.intangibleCount++;
                p.intangibleWindows[wIdx].startFrame = f;
                p.intangibleWindows[wIdx].endFrame = f;
                p.intangibleKind[wIdx] = norm;
                st.bodyWinOpen = static_cast<s8>(wIdx);
                st.bodyFromBone = isBone ? 1u : 0u;
            }
        }
    }

    // Recomputes shieldStunFrames, groundedShieldAdv, and aerialShieldAdv on
    // `profile` from either a specific hitbox index or the strongest shieldable
    // hitbox at startup (falling back to the strongest shieldable hitbox).
    inline void moveComputeShieldAdvantage(MoveProfile& profile, int hitboxIdx = -1)
    {
        s32 dmg = 0;
        u16 hitFrame = profile.startupFrame;
        bool found = false;

        if (hitboxIdx >= 0 && hitboxIdx < static_cast<int>(profile.hitboxCount))
        {
            const MoveHitboxInfo& hb = profile.hitboxes[hitboxIdx];
            if (hb.shieldable != 0u && hb.damage > 0)
            {
                dmg = hb.damage;
                hitFrame = hb.firstActiveFrame;
                found = true;
            }
        }
        else
        {
            for (int pass = 0; pass < 2 && !found; pass++)
            {
                for (u8 i = 0u; i < profile.hitboxCount; i++)
                {
                    const MoveHitboxInfo& hb = profile.hitboxes[i];
                    if (hb.shieldable != 0u && (pass == 1 || hb.firstActiveFrame == profile.startupFrame)
                        && hb.damage > dmg)
                    {
                        dmg = hb.damage;
                        hitFrame = hb.firstActiveFrame;
                        found = true;
                    }
                }
            }
        }

        profile.shieldStunFrames = found ? moveComputeShieldStun(dmg) : 0u;
        profile.groundedShieldAdv =
            (profile.shieldStunFrames > 0u && profile.faf > 0u && hitFrame > 0u)
                ? static_cast<s16>(static_cast<s32>(profile.shieldStunFrames)
                                   - (static_cast<s32>(profile.faf) - static_cast<s32>(hitFrame)))
                : 0;
        profile.aerialShieldAdv =
            (profile.shieldStunFrames > 0u && profile.rawLandingLag > 0u)
                ? static_cast<s16>(static_cast<s32>(profile.shieldStunFrames)
                                   - (static_cast<s32>(profile.lCancelLandingLag) + 1))
                : 0;
    }

    // Unified fixed-point AnimCmd subaction simulator. When `profile != NULL`,
    // populates the full MoveProfile; when `profile == NULL`, runs in duration-
    // only mode (used by moveComputeLandingLag) and returns effective frames.
    inline u16 moveRunSubaction(MoveReadU32Fn readU32, const void* ctx, u32 scriptAddr, u16 animLength,
                                s32 initialRateFixed, MoveProfile* profile, u16 subactionId)
    {
        if (profile != NULL)
        {
            memset(profile, 0, sizeof(*profile));
            profile->subactionId = subactionId;
        }
        if (animLength > kMoveMaxFrames)
        {
            animLength = kMoveMaxFrames;
        }
        s32 rate = initialRateFixed > 0 ? math::clampi(initialRateFixed, 1, 1200000) : kMoveScalarScale;
        const s32 endTarget = static_cast<s32>(animLength) * kMoveScalarScale;
        if (scriptAddr == 0u)
        {
            if (animLength == 0u)
            {
                return 0u;
            }
            s32 af = 0;
            u16 f = 1u;
            while (af + kMoveFixedEps < endTarget && f < kMoveMaxFrames)
            {
                af += rate;
                f++;
            }
            u16 tot = f > 1u ? static_cast<u16>(f - 1u) : 1u;
            if (profile != NULL)
            {
                profile->totalFrames = tot;
                profile->faf = f;
                profile->flags = kMoveFlagValid;
            }
            return tot;
        }
        if (readU32 == NULL)
        {
            return 0u;
        }

        MoveSimState st;
        memset(&st, 0, sizeof(st));
        st.readU32 = readU32;
        st.ctx = ctx;
        st.profile = profile;
        st.powerMulFixed = kMoveScalarScale;
        st.curFrame = 1u;
        st.hitSpanOpen = -1;
        st.catchSpanOpen = -1;
        st.bodyWinOpen = -1;

        u32 head = 0u, argPtr = 0u;
        if (!moveReadCmd(st, scriptAddr, head, argPtr))
        {
            return 0u;
        }

        u32 callReturn[kMoveMaxCallDepth];
        u32 callTarget[kMoveMaxCallDepth];
        u32 loopBody[kMoveMaxLoopDepth];
        s32 loopRem[kMoveMaxLoopDepth];
        u32 gotoVisited[kMoveMaxGotoVisited];
        int callDepth = 0;
        int loopDepth = 0;
        int gotoCount = 0;

        s32 clock = 0;
        s32 animFrame = 0;
        s32 waitUntil = 0;
        u16 runFlags = 0u;
        u16 steps = 0u;
        u32 pc = scriptAddr;
        bool armorActive = false;
        bool raBit30SetSeen = false;
        bool animEnded = false;
        bool inSwitch = false;
        bool switchTookCase = false;

        while (steps < kMoveMaxCmdSteps && !animEnded)
        {
            if (!moveReadCmd(st, pc, head, argPtr))
            {
                runFlags |= kMoveFlagTruncated;
                break;
            }
            steps++;
            u32 grp = head >> 24;
            u32 ty = (head >> 16) & 0xFFu;
            st.curArgPtr = argPtr;
            st.curArgc = (head >> 8) & 0xFFu;
            u32 av = 0u;

            if (grp == 0x00u)
            {
                if (ty == 0x00u || ty == 0x08u)
                {
                    if (callDepth > 0)
                    {
                        pc = callReturn[--callDepth];
                        continue;
                    }
                    break;
                }
                if ((ty == 0x01u || ty == 0x02u) && moveReadArg(st, 0u, kMoveArgScalar, av))
                {
                    s32 sv = moveClampTimerFixed(static_cast<s32>(av));
                    if (ty == 0x01u)
                    {
                        if (sv > 0)
                        {
                            s32 kMaxFixed = kMoveMaxFrames * kMoveScalarScale;
                            waitUntil = (sv >= kMaxFixed - waitUntil) ? kMaxFixed : (waitUntil + sv);
                        }
                    }
                    else if (sv > waitUntil)
                    {
                        waitUntil = sv;
                    }
                    while (clock + kMoveFixedEps < waitUntil)
                    {
                        if (animLength > 0u && animFrame + kMoveFixedEps >= endTarget)
                        {
                            animEnded = true;
                            break;
                        }
                        if (rate <= 0 || st.curFrame >= kMoveMaxFrames)
                        {
                            runFlags |= kMoveFlagTruncated;
                            animEnded = true;
                            break;
                        }
                        clock += rate;
                        animFrame += rate;
                        st.curFrame++;
                    }
                }
                else if (ty == 0x04u && moveReadArg(st, 0u, kMoveArgInt, av))
                {
                    s32 cnt = static_cast<s32>(av);
                    if (loopDepth < kMoveMaxLoopDepth)
                    {
                        if (cnt <= 0)
                        {
                            runFlags |= kMoveFlagTruncated;
                            cnt = 1;
                        }
                        loopBody[loopDepth] = pc + 8u;
                        loopRem[loopDepth++] = cnt;
                    }
                    else
                    {
                        runFlags |= kMoveFlagTruncated;
                    }
                }
                else if (ty == 0x05u && loopDepth > 0)
                {
                    if (--loopRem[loopDepth - 1] > 0)
                    {
                        pc = loopBody[loopDepth - 1];
                        continue;
                    }
                    loopDepth--;
                }
                else if (ty == 0x06u && loopDepth > 0)
                {
                    loopDepth--;
                    pc = moveSkipUntil(st, pc + 8u, 0x04u, 0x05u, steps);
                    if (pc == 0u)
                    {
                        runFlags |= kMoveFlagTruncated;
                        break;
                    }
                    continue;
                }
                else if (ty == 0x07u || ty == 0x09u)
                {
                    u32 th = 0u, ta = 0u;
                    bool okArg = moveReadArg(st, 0u, kMoveArgPtr, av) && av != 0u && (av & 3u) == 0u
                                 && moveReadCmd(st, av, th, ta);
                    if (!okArg)
                    {
                        runFlags |= kMoveFlagTruncated;
                        if (ty == 0x09u)
                        {
                            if (callDepth > 0)
                            {
                                pc = callReturn[--callDepth];
                                continue;
                            }
                            break;
                        }
                    }
                    else if (ty == 0x07u)
                    {
                        if (callDepth >= kMoveMaxCallDepth || moveHasAddr(callTarget, callDepth, av))
                        {
                            runFlags |= kMoveFlagTruncated;
                        }
                        else
                        {
                            callReturn[callDepth] = pc + 8u;
                            callTarget[callDepth++] = av;
                            pc = av;
                            continue;
                        }
                    }
                    else
                    {
                        if (moveHasAddr(gotoVisited, gotoCount, av))
                        {
                            runFlags |= kMoveFlagTruncated;
                            if (callDepth > 0)
                            {
                                pc = callReturn[--callDepth];
                                continue;
                            }
                            break;
                        }
                        if (gotoCount < kMoveMaxGotoVisited)
                        {
                            gotoVisited[gotoCount++] = av;
                        }
                        pc = av;
                        continue;
                    }
                }
                else if (ty == 0x0Au || ty == 0x10u)
                {
                    runFlags |= kMoveFlagHasConditional;
                    if (ty == 0x10u)
                    {
                        inSwitch = true;
                        switchTookCase = false;
                    }
                }
                else if (ty == 0x0Du || ty == 0x0Eu || (inSwitch && (ty == 0x18u || ((ty == 0x11u || ty == 0x12u) && switchTookCase))))
                {
                    bool sw = (ty != 0x0Du && ty != 0x0Eu);
                    if (sw)
                    {
                        inSwitch = false;
                    }
                    pc = moveSkipUntil(st, pc + 8u, sw ? 0x10u : 0x0Au, sw ? 0x13u : 0x0Fu, steps);
                    if (pc == 0u)
                    {
                        runFlags |= kMoveFlagTruncated;
                        break;
                    }
                    continue;
                }
                else if (ty == 0x11u || ty == 0x12u)
                {
                    switchTookCase = true;
                }
                else if (ty == 0x13u)
                {
                    inSwitch = false;
                    switchTookCase = false;
                }
            }
            else if (grp == 0x04u)
            {
                if (ty == 0x07u && moveReadArg(st, 0u, kMoveArgScalar, av))
                {
                    s32 sv = static_cast<s32>(av);
                    if (sv > 0)
                    {
                        runFlags |= kMoveFlagHasFsm;
                        rate = (st.curArgc >= 2u) ? moveMulFixed(rate, sv) : math::clampi(sv, 600, 3840000);
                    }
                }
                else if ((ty == 0x06u || ty == 0x14u) && moveReadArg(st, 0u, kMoveArgScalar, av))
                {
                    s32 rawSv = static_cast<s32>(av);
                    if (rawSv >= 0)
                    {
                        s32 sv = moveClampTimerFixed(rawSv);
                        animFrame = sv;
                        if (ty == 0x14u && sv > clock)
                        {
                            clock = sv;
                            if (sv > waitUntil)
                            {
                                waitUntil = sv;
                            }
                        }
                    }
                }
            }
            else if (profile != NULL)
            {
                if (grp == 0x06u)
                {
                    moveHandleGroup6(st, ty);
                }
                else if (grp == 0x12u && (ty == 0x0Au || ty == 0x0Bu) && moveReadArg(st, 0u, kMoveArgVar, av)
                         && av == kMoveVarRaBit30)
                {
                    st.hadEvent = 1u;
                    if (ty == 0x0Au)
                    {
                        if (!raBit30SetSeen)
                        {
                            if (st.curFrame > 1u)
                            {
                                profile->earlyAutoCancelEnd = static_cast<u16>(st.curFrame - 1u);
                            }
                            raBit30SetSeen = true;
                        }
                    }
                    else
                    {
                        profile->lateAutoCancelStart = st.curFrame;
                    }
                }
                else if (grp == 0x1Eu && ty == 0x00u && moveReadArg(st, 0u, kMoveArgInt, av))
                {
                    st.hadEvent = 1u;
                    if (av > 0u)
                    {
                        u32 av1 = 0u;
                        float thresh = moveReadArg(st, 1u, kMoveArgScalar, av1)
                                           ? moveScalarToFloat(static_cast<s32>(av1))
                                           : 0.0f;
                        if (!armorActive)
                        {
                            if (profile->armorStart == 0u)
                            {
                                profile->armorStart = st.curFrame;
                            }
                            armorActive = true;
                        }
                        profile->armorType = static_cast<u8>(av & 0xFFu);
                        profile->armorThreshold = thresh;
                    }
                    else if (armorActive)
                    {
                        profile->armorEnd = st.curFrame > profile->armorStart
                                                ? static_cast<u16>(st.curFrame - 1u)
                                                : profile->armorStart;
                        armorActive = false;
                    }
                }
                else if (grp == 0x64u && ty == 0x00u)
                {
                    st.hadEvent = 1u;
                    if (profile->iasaFrame == 0u)
                    {
                        profile->iasaFrame = st.curFrame;
                    }
                }
            }

            pc += 8u;
        }

        if (animLength > 0u)
        {
            while (!animEnded && animFrame + kMoveFixedEps < endTarget && rate > 0 && st.curFrame < kMoveMaxFrames)
            {
                animFrame += rate;
                st.curFrame++;
            }
        }
        u16 totalF =
            st.curFrame > 1u ? static_cast<u16>(st.curFrame - 1u) : ((animLength > 0u || st.hadEvent) ? 1u : 0u);
        if (profile == NULL)
        {
            return totalF;
        }

        if (steps >= kMoveMaxCmdSteps)
        {
            runFlags |= kMoveFlagTruncated;
        }
        profile->flags |= static_cast<u16>(runFlags | kMoveFlagValid);
        profile->cmdStepsUsed = steps;
        profile->totalFrames = totalF;

        if (animLength > 0u)
        {
            profile->faf = (profile->iasaFrame > 0u && profile->iasaFrame < st.curFrame) ? profile->iasaFrame
                                                                                          : st.curFrame;
        }
        else if (profile->iasaFrame > 0u)
        {
            profile->faf = profile->iasaFrame;
        }
        else if (totalF > 0u)
        {
            profile->faf = static_cast<u16>(totalF + 1u);
        }

        u16 closeAt = totalF > 0u ? totalF : st.curFrame;
        moveCloseHitboxes(st, -1, closeAt);
        if (st.hitSpanOpen >= 0)
        {
            moveCloseWin(profile->activeSpans[st.hitSpanOpen], closeAt);
        }
        if (st.catchSpanOpen >= 0)
        {
            moveCloseWin(profile->activeSpans[st.catchSpanOpen], closeAt);
        }
        if (st.bodyWinOpen >= 0)
        {
            moveCloseWin(profile->intangibleWindows[st.bodyWinOpen], closeAt);
        }
        if (armorActive)
        {
            profile->armorEnd = closeAt >= profile->armorStart ? closeAt : profile->armorStart;
        }

        moveComputeShieldAdvantage(*profile);
        return totalF;
    }

    inline bool moveDecodeSubaction(MoveReadU32Fn readU32, const void* ctx, u32 scriptAddr, u16 animLength,
                                    MoveProfile& profile, u16 subactionId = 0u)
    {
        moveRunSubaction(readU32, ctx, scriptAddr, animLength, kMoveScalarScale, &profile, subactionId);
        return (profile.flags & kMoveFlagValid) != 0u;
    }

    inline void moveComputeLandingLag(MoveProfile& profile, MoveReadU32Fn readU32, const void* ctx,
                                      u32 landingScriptAddr, u16 landingAnimLength, u16 paramLagFrames = 0u)
    {
        u16 raw = 0u;
        if (landingAnimLength > 0u)
        {
            if (landingAnimLength > kMoveMaxFrames)
            {
                landingAnimLength = kMoveMaxFrames;
            }
            s32 initRate = kMoveScalarScale;
            if (paramLagFrames > 0u)
            {
                initRate = (static_cast<s32>(landingAnimLength) * kMoveScalarScale
                            + static_cast<s32>(paramLagFrames) / 2)
                           / static_cast<s32>(paramLagFrames);
            }
            raw = moveRunSubaction(readU32, ctx, landingScriptAddr, landingAnimLength, initRate, NULL, 0u);
        }
        else if (paramLagFrames > 0u)
        {
            raw = paramLagFrames;
        }
        profile.rawLandingLag = raw > 255u ? static_cast<u8>(255u) : static_cast<u8>(raw);
        profile.lCancelLandingLag = static_cast<u8>(profile.rawLandingLag / 2u);
        moveComputeShieldAdvantage(profile);
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
}
}
