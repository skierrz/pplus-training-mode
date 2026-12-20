#include "extra/scenario_presets_core.h"
#include "extra/scenario_presets_core_internal.h"

#include <cstdio>
#include <string.h>

#include "extra/net_alloc.h"
#include "main/cpu/fighter_input.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"

namespace tm {
namespace extra {
    using namespace scenario_detail;
    static inline void cpuEmit(ScenarioCpuOutput& out, u32 btn, float sx, float sy)
    {
        out.buttons = btn;
        out.stickX = sx;
        out.stickY = sy;
    }

    static inline void cpuCStick(ScenarioCpuOutput& out, float sx, float sy)
    {
        cpuEmit(out, cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick, sx, sy);
    }

    static inline void cpuResetPhase(ScenarioCpuState& st, u8 cd, bool clearDelay)
    {
        st.phase = 0;
        st.timer = 0;
        if (clearDelay) st.delay = 0;
        if (cd != 0) st.cooldown = cd;
    }

    static inline void cpuSetPhase(ScenarioCpuState& st, u8 phase, u8 timer = 0)
    {
        st.phase = phase;
        st.timer = timer;
    }

    static inline bool cpuFaceTarget(const ScenarioCpuInput& in, float toward, ScenarioCpuOutput& out)
    {
        if (in.cpuLr * toward < 0.0f)
        {
            out.stickX = toward * 0.45f;
            return true;
        }
        return false;
    }

#pragma dont_inline on
    static bool tickCooldown(ScenarioCpuState& st)
    {
        if (st.cooldown > 0)
        {
            st.cooldown--;
            return true;
        }
        return false;
    }

    static void emitAtkReset(ScenarioCpuState& st, ScenarioCpuOutput& out)
    {
        out.buttons = cpu::button::kAttack;
        cpuResetPhase(st, 40, true);
    }

    enum { kBtnAtk = 0, kBtnSpec = 1, kBtnCStk = 2 };

    static u32 decodeBtn(u8 k)
    {
        static const u32 kBtns[3] = {
            cpu::button::kAttack, cpu::button::kSpecial,
            cpu::button::kAttack | cpu::button::kSmash | cpu::button::kCStick
        };
        return kBtns[k < 3 ? k : 0];
    }

    static void emitScaled(ScenarioCpuOutput& out, u8 btnKind, float toward, s8 sx20, s8 sy20)
    {
        cpuEmit(out, decodeBtn(btnKind), toward * i2fScale(sx20, 0.05f), i2fScale(sy20, 0.05f));
    }

    // 0 = Nair, 1 = Fair, 2 = Uair, 3 = Dair, 4 = Bair
    static void emitAirAtk(ScenarioCpuOutput& out, u8 dir, float lr)
    {
        if (dir == 0) out.buttons = cpu::button::kAttack;
        else cpuCStick(out, dir == 1 ? lr : (dir == 4 ? -lr : 0.0f), dir == 2 ? 1.0f : (dir == 3 ? -1.0f : 0.0f));
    }

    static bool isRecoveryApproachStatus(int s, int ftKind)
    {
        // Ness (0x0A) & Lucas (0x1A): 0x114=PKT1 start, 0x11A=PKT1 aim loop,
        // 0x11B=PKT1 fizzle, 0x11C=PKT2 rocket launch, 0x11D=wall bonk.
        // Trigger ONLY on active PKT2 rocket (0x11C), not while hovering/aiming.
        if (ftKind == 0x0A || ftKind == 0x1A)
        {
            return s == 0x11C;
        }
        return s == game::kStatusSpecialHi || s == game::kStatusSpecialS
               || (s >= 0x117 && s < 0x130) // teleports, Cypher, R.O.B. boost, Float/Hover
               || (s >= 0x84 && s <= 0x88); // Glides (Meta Knight, Charizard, Pit)
    }

    static float stickDivClamp(float num, float div, float lim)
    {
        return clampf(num / div, -lim, lim);
    }

    static bool cpuApproachOrFace(const ScenarioCpuInput& in, float absDx, float toward, float maxDist, float walkSpd,
                                  bool needFace, ScenarioCpuOutput& out)
    {
        if (absDx > maxDist)
        {
            out.stickX = toward * walkSpd;
            return true;
        }
        return needFace && cpuFaceTarget(in, toward, out);
    }

    static bool cpuWaitDelay(ScenarioCpuState& st, u32 rng, u8 base, u8 span)
    {
        if (st.phase == 0)
        {
            if (st.delay == 0)
            {
                st.delay = static_cast<u8>(base + (rng % span));
                st.timer = 0;
            }
            st.timer++;
            if (st.timer < st.delay)
            {
                return true;
            }
            st.phase = 1;
            st.timer = 0;
        }
        return false;
    }

    static bool cpuAirWaitEnd(ScenarioCpuState& st, bool cpuAir, u8 maxT, u8 cd, bool clearDelay)
    {
        st.timer++;
        if (!cpuAir || st.timer >= maxT)
        {
            cpuResetPhase(st, cd, clearDelay);
            return true;
        }
        return false;
    }

    static bool cpuTryFastfall(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out, float maxVy)
    {
        if (in.cpuAir && in.cpuVy <= maxVy && (st.flags & kCpuFlagFastfell) == 0u)
        {
            out.stickY = -1.0f;
            st.flags |= kCpuFlagFastfell;
            return true;
        }
        return false;
    }

    static bool stepShDairFastfall(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out,
                                   float dx, float absDx, float toward, float approachDist, float jumpStick,
                                   float ffVy)
    {
        if (st.phase == 1)
        {
            if (!in.cpuAir && in.cpuCanAct && !cpuApproachOrFace(in, absDx, toward, approachDist, 0.70f, true, out))
            {
                cpuEmit(out, cpu::button::kJump, toward * jumpStick, 0.0f);
                st.flags = 0;
                cpuSetPhase(st, 2);
            }
            return false;
        }
        if (st.phase == 2)
        {
            st.timer++;
            if (in.cpuAir)
            {
                cpuCStick(out, 0.0f, -1.0f);
                cpuSetPhase(st, 3);
            }
            else if (st.timer >= 10) cpuSetPhase(st, 1);
            else out.stickX = toward * jumpStick;
            return false;
        }
        if (st.phase == 3)
        {
            if (in.cpuAir)
            {
                out.stickX = stickDivClamp(dx, 8.0f, 1.0f);
                cpuTryFastfall(in, st, out, ffVy);
            }
            else if (in.cpuCanAct)
            {
                cpuSetPhase(st, 4);
                return true;
            }
            return false;
        }
        return true;
    }

    static void runGroundPoke(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out, int idx,
                              float absDx, float toward)
    {
        struct PokeSpec { u8 dist2, walk20, btn, face, cd; s8 sx20, sy20; };
        static const PokeSpec kPoke[4] = {
            {26, 13, kBtnCStk, 1, 38, 20, 0},   // Fsmash
            {23, 13, kBtnAtk, 1, 38, 11, 0},    // Ftilt
            {20, 12, kBtnCStk, 0, 34, 0, -20},  // Dsmash
            {20, 12, kBtnAtk, 0, 34, 0, 11}     // Utilt
        };
        const PokeSpec& pk = kPoke[idx];
        if (!in.cpuAir && in.cpuCanAct
            && !cpuApproachOrFace(in, absDx, toward, i2fScale(pk.dist2, 0.5f), i2fScale(pk.walk20, 0.05f),
                                  pk.face != 0, out))
        {
            emitScaled(out, pk.btn, toward, pk.sx20, pk.sy20);
            cpuResetPhase(st, pk.cd, true);
        }
    }
    static float sdiSimY(float y0, float vy0, float grav, float maxFall, int frames)
    {
        float y = y0;
        float vy = vy0;
        for (int i = 0; i < frames; i++)
        {
            vy -= grav;
            if (vy < -maxFall) vy = -maxFall;
            y += vy;
        }
        return y;
    }

    static void stepSdiCpu(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out,
                           float dx, float absDx, float toward, bool cpuGndAct)
    {
        // Offstage airborne CPU hands control back to extraPPlusRecovery instead of SDing.
        if (in.cpuAir && in.floorValid
            && (in.cpuX < in.floorLeftX - 4.0f || in.cpuX > in.floorRightX + 4.0f))
        {
            out.active = false;
            return;
        }
        out.active = true;
        // Hold CPU calmly neutral once the rep is graded/whiffed or single-attack finished.
        if (in.sdiHoldIdle)
        {
            return;
        }
        const u8 rt = (in.sdiRoutineId != kSdiRtAuto && in.sdiRoutineId < kSdiRtCount)
                          ? in.sdiRoutineId
                          : ((in.multiHitMove != kMultiHitAuto && in.multiHitMove < kMultiHitMoveCount)
                                 ? multiHitMoveToRoutineId(in.multiHitMove)
                                 : sdiResolveRoutine(in.cpuFtKind, 0u));
        if (rt == kSdiRtFoxUthrow)
        {
            bool holdingHmn = isCaptureHoldStatus(in.hmnStatus) || in.cpuStatus == game::kStatusCatchPull
                              || in.cpuStatus == game::kStatusCatchDashPull || in.cpuStatus == game::kStatusCatchWait;
            if (st.phase == 0)
            {
                if (holdingHmn) { cpuSetPhase(st, 1); st.delay = 0; return; }
                if (tickCooldown(st)) return;
                if (cpuGndAct && !cpuApproachOrFace(in, absDx, toward, 7.5f, 0.70f, true, out))
                {
                    out.buttons = cpu::button::kAttack | cpu::button::kGuard;
                    st.cooldown = 16;
                }
                return;
            }
            if (st.phase == 1)
            {
                if (!holdingHmn) { cpuSetPhase(st, in.cpuStatus == game::kStatusThrow ? 2 : 0); return; }
                // Never gate ThrowHi on idleGateActive: players intentionally hold Throw DI while grabbed.
                if (st.delay == 0)
                {
                    u8 base = in.leniency == 2 ? 6u : (in.leniency == 0 ? 12u : 8u);
                    st.delay = static_cast<u8>(base + (in.rng % 7u));
                    st.timer = 0;
                }
                if (st.timer < 255) st.timer++;
                if (st.timer >= st.delay && in.cpuStatus == game::kStatusCatchWait)
                {
                    out.stickY = 1.0f;
                    if (st.timer >= static_cast<u8>(st.delay + 12u))
                    {
                        cpuResetPhase(st, 6, true);
                    }
                }
                return;
            }
            if (st.phase == 2)
            {
                if (in.cpuStatus != game::kStatusThrow && cpuGndAct) { st.flags = 0; cpuSetPhase(st, 3); }
                return;
            }
            float hGrav = (in.hmnGrav > 0.005f && in.hmnGrav < 1.0f) ? in.hmnGrav : 0.11f;
            float hMaxF = (in.hmnMaxFall > 0.2f && in.hmnMaxFall < 8.0f) ? in.hmnMaxFall : 2.0f;
            // After ThrowHi (34f post-release), victim gravity is at terminal -maxFall so
            // net vy decelerates at Brawl's 0.051 u/f^2 knockback decay while in hitstun;
            // switch to full fighter gravity once hitstun is nearly over (<= 5f).
            float effHGrav = (in.hmnHitstun > 5) ? 0.051f : hGrav;
            float flY = in.floorValid ? in.floorY : 0.0f;
            float effFloorY = (in.sdiFloorY > flY) ? in.sdiFloorY : flY;

            if (st.phase == 3)
            {
                if (st.timer < 255) st.timer++;
                // Predict victim 10f ahead (3f jumpsquat + 7f U-Air startup), clamped to
                // any stage floor or pass-through platform directly beneath the victim.
                float hx10 = in.hmnX + in.hmnVx * 10.0f;
                float hy10 = sdiSimY(in.hmnY, in.hmnVy, effHGrav, hMaxF, 10);
                if (hy10 < effFloorY) hy10 = effFloorY;
                float dx10 = hx10 - in.cpuX;
                bool movingToward = (in.cpuVx * dx10 > 0.25f) && math::absf(in.cpuVx) >= 1.2f;
                float jumpReachX = movingToward ? 12.0f : 8.5f;
                bool nearEdge = in.floorValid
                                && ((dx10 < 0.0f && in.cpuX <= in.floorLeftX + 5.0f)
                                    || (dx10 > 0.0f && in.cpuX >= in.floorRightX - 5.0f));
                float urgentReach = movingToward ? 18.5f : 14.0f;
                bool lowUrgent = (hy10 <= effFloorY + 14.0f && in.hmnVy < 0.0f && math::absf(dx10) <= urgentReach);
                if (cpuGndAct && (math::absf(dx10) <= jumpReachX || lowUrgent || nearEdge || st.timer >= 24))
                {
                    float targetRelY = hy10 - in.cpuY;
                    if (targetRelY <= 23.5f && effFloorY <= flY + 2.0f) st.flags |= kCpuFlagShortHop;
                    else st.flags &= static_cast<u8>(~kCpuFlagShortHop);
                    cpuEmit(out, cpu::button::kJump, stickDivClamp(dx10 - in.cpuVx * 5.0f, 6.0f, 1.0f), 0.0f);
                    cpuSetPhase(st, 4);
                }
                else
                {
                    // Full dash/run underneath at 2.20 u/f instead of jumping early into slow air drift.
                    out.stickX = (dx10 >= 0.0f) ? 1.0f : -1.0f;
                }
                return;
            }
            if (st.phase == 4)
            {
                if (st.timer < 255) st.timer++;
                float px7 = in.hmnX + in.hmnVx * 7.0f;
                float foxX7Base = in.cpuX + in.cpuVx * 7.0f;
                float driftX = stickDivClamp(px7 - foxX7Base, 4.5f, 1.0f);
                if (!in.cpuAir)
                {
                    // Check platform/ground return BEFORE emitting jump so landing never double-jumps.
                    if (st.timer >= 10)
                    {
                        if ((st.flags & kCpuFlagDone) != 0u)
                        {
                            cpuSetPhase(st, 6);
                        }
                        else
                        {
                            st.flags |= kCpuFlagDone;
                            cpuSetPhase(st, 3);
                        }
                        return;
                    }
                    if ((st.flags & kCpuFlagShortHop) == 0u)
                    {
                        cpuEmit(out, cpu::button::kJump, driftX, 0.0f);
                    }
                    else
                    {
                        out.stickX = driftX;
                    }
                    return;
                }
                // Ballistic intercept over Hit 1 (t=7..8f) and land-safety check (t=9f SH / t=11f FH).
                bool usedDj = (st.flags & kCpuFlagUsedDj) != 0u;
                float foxGrav = (usedDj && in.cpuVy > 1.0f) ? 0.19f : 0.23f;
                float simFoxY7 = sdiSimY(in.cpuY, in.cpuVy, foxGrav, 2.80f, 7);
                float simFoxY8 = sdiSimY(in.cpuY, in.cpuVy, foxGrav, 2.80f, 8);
                float simFoxY9 = sdiSimY(in.cpuY, in.cpuVy, foxGrav, 2.80f, 9);
                float simFoxY11 = sdiSimY(in.cpuY, in.cpuVy, foxGrav, 2.80f, 11);
                float simHmnY7 = sdiSimY(in.hmnY, in.hmnVy, effHGrav, hMaxF, 7);
                float simHmnY8 = sdiSimY(in.hmnY, in.hmnVy, effHGrav, hMaxF, 8);
                if (simHmnY7 < effFloorY) simHmnY7 = effFloorY;
                if (simHmnY8 < effFloorY) simHmnY8 = effFloorY;
                float estFoxX7 = foxX7Base + clampf(px7 - foxX7Base, -4.5f, 4.5f);
                float errX7 = math::absf(px7 - estFoxX7);
                float dy7 = simHmnY7 - simFoxY7;
                float dy8 = simHmnY8 - simFoxY8;
                bool isSh = (st.flags & kCpuFlagShortHop) != 0u;
                bool safeNoLand = isSh ? (simFoxY9 > flY + 0.5f) : (simFoxY11 > flY + 1.5f);
                bool hit1YOk = (dy7 >= -2.5f && dy7 <= 16.5f) || (dy8 >= -2.5f && dy8 <= 16.5f);
                bool fallingCatch = (in.cpuVy <= 0.5f && dy7 >= -3.5f && dy7 <= 17.5f);
                bool lowShCatch = (isSh && simHmnY7 <= effFloorY + 8.0f && dy7 >= -11.5f && dy7 <= 16.5f);
                bool djPlatCatch = (usedDj && !in.hmnAir && dy7 >= 5.0f && dy7 <= 19.0f);
                bool canDjEdge = (in.lastButtons & cpu::button::kJump) == 0u;
                bool wantHighDj = canDjEdge
                                  && ((simHmnY7 > flY + 42.0f && st.timer >= 5)
                                      || (simHmnY7 > flY + 34.0f && st.timer >= 8 && in.cpuVy <= 2.0f));
                if (!usedDj && !isSh && dy7 > 17.0f && wantHighDj)
                {
                    st.flags |= kCpuFlagUsedDj;
                    cpuEmit(out, cpu::button::kJump, driftX, 0.0f);
                }
                else if (safeNoLand && errX7 <= 10.5f && (hit1YOk || fallingCatch || lowShCatch || djPlatCatch))
                {
                    cpuCStick(out, 0.0f, 1.0f);
                    cpuSetPhase(st, 5);
                }
                else
                {
                    out.stickX = driftX;
                }
                return;
            }
            if (st.phase == 5)
            {
                if (in.cpuAir)
                {
                    float tx4 = (in.hmnX + in.hmnVx * 4.0f) - (in.cpuX + in.cpuVx * 4.0f);
                    out.stickX = stickDivClamp(tx4, 4.0f, 1.0f);
                }
                else cpuSetPhase(st, 6);
            }
            else if (st.phase == 6 && !in.cpuAir && cpuGndAct && in.hmnHitstun == 0 && ++st.timer >= 36)
            {
                cpuResetPhase(st, 24, true);
            }
            return;
        }

        if (rt == kSdiRtLucasDairUsm)
        {
            if (tickCooldown(st) || cpuWaitDelay(st, in.rng, 8, 16)) return;
            if (stepShDairFastfall(in, st, out, dx, absDx, toward, 10.5f, 0.70f, 0.1f))
            {
                if (st.phase == 4)
                {
                    if (st.timer < 255) st.timer++;
                    if (cpuGndAct && !cpuApproachOrFace(in, absDx, toward, 7.0f, 0.70f, true, out))
                    {
                        cpuCStick(out, 0.0f, 1.0f);
                        cpuSetPhase(st, 5);
                    }
                    else if (!cpuGndAct && st.timer >= 45)
                    {
                        cpuResetPhase(st, 12, true);
                    }
                }
                else if (st.phase == 5 && !in.cpuAir && cpuGndAct && in.hmnHitstun == 0 && ++st.timer >= 36)
                {
                    cpuResetPhase(st, 24, true);
                }
            }
            return;
        }

        if (rt == kSdiRtLucasUsmash || rt == kSdiRtSquirtleUsm || rt == kSdiRtSonicUsm || rt == kSdiRtPeachDsmash)
        {
            bool isPeach = (rt == kSdiRtPeachDsmash);
            if (tickCooldown(st) || cpuWaitDelay(st, in.rng, isPeach ? 8 : 10, isPeach ? 16 : 19)) return;
            float range = (rt == kSdiRtSonicUsm || isPeach) ? 6.0f : 6.5f;
            if (st.phase == 1 && cpuGndAct && !cpuApproachOrFace(in, absDx, toward, range, 0.72f, true, out))
            {
                cpuCStick(out, 0.0f, isPeach ? -1.0f : 1.0f);
                cpuSetPhase(st, 2);
            }
            else if (st.phase == 2 && !in.cpuAir && cpuGndAct && in.hmnHitstun == 0 && ++st.timer >= 36)
            {
                cpuResetPhase(st, 24, true);
            }
            return;
        }

        if (rt == kSdiRtFoxDrillShine)
        {
            if (tickCooldown(st) || cpuWaitDelay(st, in.rng, 6, 13)) return;
            if (stepShDairFastfall(in, st, out, dx, absDx, toward, 11.0f, 0.65f, 0.15f))
            {
                if (st.phase == 4)
                {
                    if (st.timer < (in.leniency == 0 ? 2u : 0u)) { st.timer++; return; }
                    if (cpuGndAct) { cpuEmit(out, cpu::button::kSpecial, 0.0f, -1.0f); cpuSetPhase(st, 5); }
                    else if (++st.timer >= 45) { cpuResetPhase(st, 12, true); }
                }
                else if (st.phase == 5)
                {
                    st.timer++;
                    if (st.timer <= 4) out.buttons = cpu::button::kSpecial;
                    else
                    {
                        out.buttons = cpu::button::kJump;
                        if (st.timer >= 6) cpuSetPhase(st, 6);
                    }
                }
                else if (st.phase == 6 && !in.cpuAir && cpuGndAct && in.hmnHitstun == 0 && ++st.timer >= 36)
                {
                    cpuResetPhase(st, 24, true);
                }
            }
            return;
        }

        if (rt == kSdiRtMkTornado)
        {
            if (tickCooldown(st) || cpuWaitDelay(st, in.rng, 8, 14)) return;
            if (st.phase == 1)
            {
                if (cpuGndAct && !cpuApproachOrFace(in, absDx, toward, 9.5f, 0.72f, false, out))
                {
                    cpuEmit(out, cpu::button::kSpecial, 0.0f, 0.0f);
                    cpuSetPhase(st, 2, 1);
                }
            }
            else if (st.phase == 2)
            {
                st.timer++;
                out.stickX = stickDivClamp(dx, 6.0f, 0.85f);
                if ((st.timer & 1) == 0 && (in.lastButtons & cpu::button::kSpecial) == 0)
                {
                    out.buttons = cpu::button::kSpecial;
                }
                if (st.timer >= 24) cpuResetPhase(st, 30, true);
            }
            return;
        }

        if (rt == kSdiRtNessPkFire)
        {
            if (tickCooldown(st) || cpuWaitDelay(st, in.rng, 8, 16)) return;
            if (st.phase == 1)
            {
                if (!cpuGndAct) return;
                bool backSafe = !in.floorValid
                                || (toward > 0.0f ? (in.cpuX - in.floorLeftX >= 12.0f)
                                                  : (in.floorRightX - in.cpuX >= 12.0f));
                if (absDx < 8.0f && backSafe)
                {
                    out.stickX = -toward * 0.65f;
                    return;
                }
                if (cpuApproachOrFace(in, absDx, toward, 16.0f, 0.68f, true, out)) return;
                emitScaled(out, kBtnSpec, toward, 20, 0);
                cpuSetPhase(st, 2);
            }
            else if (st.phase == 2 && !in.cpuAir && cpuGndAct && in.hmnHitstun == 0 && ++st.timer >= 42)
            {
                cpuResetPhase(st, 26, true);
            }
            return;
        }

        u8 move = kMultiHitDownAir;
        if (rt == kSdiRtPikaFair) move = kMultiHitFair;
        else if (rt >= kSdiRtNair && rt <= kSdiRtDownB) move = static_cast<u8>(kMultiHitNair + (rt - kSdiRtNair));
        else move = resolveMultiHitMove(in.multiHitMove, in.cpuFtKind);
        if (st.lastMove != move) { scenarioCpuStateReset(st); st.lastMove = move; }
        if (tickCooldown(st)) return;

        if (move >= kMultiHitNair && move <= kMultiHitDownAir)
        {
            float takeoffDiv = move == kMultiHitUpAir ? 14.0f : (move == kMultiHitFair ? 11.0f : 9.0f);
            float approachDist = move == kMultiHitFair ? 10.5f : 8.5f;
            float takeoffSteerX = stickDivClamp(dx, takeoffDiv, 1.0f);
            float airSteerX = stickDivClamp(dx - in.cpuVx * 8.0f, 3.0f, 1.0f);
            if (st.phase == 0)
            {
                if (cpuGndAct)
                {
                    if (absDx > approachDist || (in.hmnAir && in.hmnY > in.cpuY + 18.0f))
                    {
                        out.stickX = stickDivClamp(dx, 5.0f, 0.55f);
                        return;
                    }
                    if (move == kMultiHitFair && cpuFaceTarget(in, toward, out)) return;
                    cpuEmit(out, cpu::button::kJump, takeoffSteerX, 0.0f);
                    cpuSetPhase(st, 1);
                }
            }
            else if (st.phase == 1)
            {
                st.timer++;
                if (in.cpuAir)
                {
                    if (move == kMultiHitUpAir) { out.stickX = airSteerX; cpuSetPhase(st, 2, 1); }
                    else
                    {
                        emitAirAtk(out, move == kMultiHitDownAir ? 3 : (move == kMultiHitFair ? 1 : 0), in.cpuLr);
                        cpuSetPhase(st, 3);
                    }
                }
                else if (st.timer >= 12) cpuResetPhase(st, 0, false);
                else out.stickX = takeoffSteerX;
            }
            else if (st.phase == 2)
            {
                if (!in.cpuAir) { cpuResetPhase(st, 0, false); return; }
                st.timer++;
                bool readyForUpAir =
                    in.hmnAir ? (st.timer >= kUpAirAirborneDelay)
                              : ((st.timer >= kUpAirMinFrames && in.cpuVy <= 0.25f && in.cpuY <= in.hmnY + 12.0f)
                                 || st.timer >= kUpAirMaxFrames);
                if (readyForUpAir) { emitAirAtk(out, 2, in.cpuLr); cpuSetPhase(st, 3); }
                else out.stickX = airSteerX;
            }
            else if (!cpuAirWaitEnd(st, in.cpuAir, 30, 10, false)) out.stickX = airSteerX;
            return;
        }

        struct GroundSdiSpec {
            u8 range2, walk20, btn, needFace, mash, steerMax20, endT, cd;
            s8 sx20, sy20, steerDiv;
        };
        static const GroundSdiSpec kGnd[4] = {
            {17, 13, kBtnAtk, 1, 1, 0, 24, 22, 0, 0, 0},
            {16, 12, kBtnSpec, 1, 0, 9, 14, 26, 0, 20, 6},
            {28, 12, kBtnSpec, 0, 0, 20, 12, 22, 20, 0, -1},
            {16, 12, kBtnSpec, 0, 1, 11, 16, 24, 0, -20, 5}
        };
        const GroundSdiSpec& g = kGnd[move >= kMultiHitRapidJab && move <= kMultiHitDownB ? (move - kMultiHitRapidJab) : 0];
        if (st.phase == 0)
        {
            if (cpuGndAct && !cpuApproachOrFace(in, absDx, toward, i2fScale(g.range2, 0.5f), i2fScale(g.walk20, 0.05f),
                                                g.needFace != 0, out))
            {
                emitScaled(out, g.btn, toward, g.sx20, g.sy20);
                cpuSetPhase(st, 1, g.mash);
            }
        }
        else
        {
            st.timer++;
            if (g.steerDiv < 0) out.stickX = toward;
            else if (g.steerDiv > 0) out.stickX = stickDivClamp(dx, i2f(g.steerDiv), i2fScale(g.steerMax20, 0.05f));
            u32 btn = decodeBtn(g.btn);
            if (g.mash != 0 && (st.timer & 1) == 0 && (in.lastButtons & btn) == 0) out.buttons = btn;
            if (st.timer >= g.endT) cpuResetPhase(st, g.cd, false);
        }
    }

    static void stepLedgetechCpu(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out,
                                 float absDx, float toward, bool cpuGndAct)
    {
        u8 atk = in.ledgetechAttack < kLtAtkRandom ? in.ledgetechAttack : static_cast<u8>(kLtAtkFsmash);
        if (ledgetechIsOffstageDair(atk))
        {
            if ((st.flags & kCpuFlagDone) != 0u)
            {
                // Re-arm Timed Offstage D-Air cleanly once CPU lands back onstage (supports Auto-Reset: Off).
                if (in.ledgetechTiming == kLtTimeTimed && !in.cpuAir && cpuGndAct && in.hmnHitstun == 0)
                {
                    st.flags &= static_cast<u8>(~kCpuFlagDone);
                    cpuResetPhase(st, 12, false);
                }
                return;
            }
            if (in.ledgetechTiming == kLtTimeHoldActive)
            {
                if (in.hmnHitstun > 0) { st.flags |= kCpuFlagDone; return; }
                out.active = true;
                if (st.phase == 0 && in.cpuAir) { cpuCStick(out, 0.0f, -1.0f); cpuSetPhase(st, 1); }
                return;
            }
            u8 startup = ledgetechMoveStartup(kLtModeOffstageSpike, 0u, atk);
            if (st.phase == 0)
            {
                out.active = true;
                float tLead = i2f(10 + startup);
                float predX = in.hmnX + in.hmnVx * tLead;
                float predY = in.hmnY + in.hmnVy * tLead;
                bool tetherReeling = in.hmnStatus == game::kStatusAirLassoRewind
                                     || (in.hmnStatus == game::kStatusAirLassoHang && in.hmnY >= in.ledgeY - 40.0f);
                bool upBApproach = isRecoveryApproachStatus(in.hmnStatus, in.hmnFtKind)
                                   && math::absf(in.hmnX - in.ledgeX) <= 26.0f && in.hmnY >= in.ledgeY - 36.0f;
                if (cpuGndAct && in.hmnHitstun == 0
                    && (tetherReeling || upBApproach
                        || (math::absf(predX - in.ledgeX) <= 22.0f && predY >= in.ledgeY - 34.0f
                            && predY <= in.ledgeY + 18.0f)))
                {
                    out.stickX = in.outward;
                    cpuSetPhase(st, 1);
                }
                return;
            }
            if (st.phase == 1)
            {
                out.active = true;
                out.stickX = in.outward;
                if (in.cpuAir) cpuSetPhase(st, 2);
                return;
            }
            if (st.phase == 2)
            {
                out.active = true;
                st.timer++;
                float px = in.hmnX + in.hmnVx * i2f(startup);
                float py = in.hmnY + in.hmnVy * i2f(startup);
                if ((math::absf(px - in.cpuX) <= 13.0f && py <= in.cpuY + 8.0f && py >= in.cpuY - 28.0f)
                    || st.timer >= 14)
                {
                    cpuCStick(out, 0.0f, -1.0f);
                    cpuSetPhase(st, 3);
                }
                else out.stickX = stickDivClamp(in.hmnX - in.cpuX, 8.0f, 1.0f);
                return;
            }
            if (st.phase == 3)
            {
                st.timer++;
                if (in.hmnHitstun > 0 || !in.cpuAir || st.timer >= 20) st.flags |= kCpuFlagDone;
                else out.active = true;
            }
            return;
        }

        bool isLedgeDrop = (atk == kLtAtkLedgeBair);
        if (isLedgeDrop && st.phase > 0)
        {
            // Ledge-Drop B-Air: phase 1 run off to grab ledge -> phase 2 ledge drop -> phase 3 bair.
            if (st.phase == 1)
            {
                out.active = true;
                st.timer++;
                if (in.cpuStatus == game::kStatusCliffCatch || in.cpuStatus == game::kStatusCliffWait)
                {
                    cpuSetPhase(st, 2);
                }
                else if (st.timer >= 28) cpuResetPhase(st, 16, false);
                else out.stickX = in.cpuAir ? -in.outward : in.outward;
            }
            else if (st.phase == 2)
            {
                out.active = true;
                st.timer++;
                if (in.cpuStatus == game::kStatusCliffWait && st.timer >= 3)
                {
                    out.stickX = in.outward * 0.65f;
                    cpuSetPhase(st, 3);
                }
                else if (in.cpuStatus != game::kStatusCliffCatch && in.cpuStatus != game::kStatusCliffWait)
                {
                    cpuSetPhase(st, 3);
                }
            }
            else if (st.phase == 3)
            {
                out.active = true;
                st.timer++;
                if (in.cpuAir && in.cpuStatus != game::kStatusCliffWait)
                {
                    emitAirAtk(out, 4, in.cpuLr);
                    cpuSetPhase(st, 4);
                }
                else if (st.timer >= 10) cpuResetPhase(st, 16, false);
            }
            else
            {
                st.timer++;
                if (!in.cpuAir || st.timer >= 16) cpuResetPhase(st, 18, false);
                else { out.active = true; out.stickX = -in.outward; }
            }
            return;
        }

        if (tickCooldown(st)) return;
        float tLead = i2f(ledgetechMoveStartup(kLtModeBelowLedge, 0u, atk));
        float predX = in.hmnX + in.hmnVx * tLead;
        float predY = in.hmnY + in.hmnVy * tLead;
        float lenAdj = in.leniency == 2 ? -1.5f : (in.leniency == 0 ? 2.0f : 0.0f);
        float maxX = 12.4f + maxf(0.0f, i2f(in.spacingOffset)) + lenAdj;
        bool tetherTrigger = in.hmnStatus == game::kStatusAirLassoRewind
                             || (in.hmnStatus == game::kStatusAirLassoHang && in.hmnY >= in.ledgeY - 40.0f
                                 && (in.hmnVy > 0.1f || math::absf(in.hmnX - in.ledgeX) <= 22.0f));
        bool upBTrigger = isRecoveryApproachStatus(in.hmnStatus, in.hmnFtKind)
                          && math::absf(in.hmnX - in.ledgeX) <= 28.0f && in.hmnY >= in.ledgeY - 36.0f
                          && in.hmnY <= in.ledgeY + 14.0f
                          && (in.hmnVy > 0.6f || math::absf(in.hmnX - in.ledgeX) <= 18.0f);
        bool inBox = in.ledgetechTiming == kLtTimeHoldActive
                     || tetherTrigger || upBTrigger
                     || (math::absf(predX - in.cpuX) <= maxX && predY >= in.cpuY - 16.0f && predY <= in.cpuY + 18.0f)
                     || (absDx <= maxX && in.hmnY >= in.cpuY - 18.0f && in.hmnY <= in.cpuY + 20.0f);
        if (cpuGndAct && inBox && in.hmnHitstun == 0)
        {
            out.active = true;
            if (isLedgeDrop)
            {
                out.stickX = in.outward;
                cpuSetPhase(st, 1);
                return;
            }
            if (cpuFaceTarget(in, toward, out)) return;
            // Matches LedgetechAttack: 0=F-Smash, 1=D-Smash, 2=D-Tilt, 3=F-Tilt.
            struct LtAtkSpec { u8 btn; s8 sx20; s8 sy20; u8 cd; };
            static const LtAtkSpec kLt[4] = {
                {kBtnCStk, 20, 0, 28},  // F-Smash
                {kBtnCStk, 0, -20, 26}, // D-Smash
                {kBtnAtk, 0, -11, 16},  // D-Tilt
                {kBtnAtk, 11, 0, 18}    // F-Tilt
            };
            u8 idx = atk < 4 ? atk : 0u;
            emitScaled(out, kLt[idx].btn, toward, kLt[idx].sx20, kLt[idx].sy20);
            st.cooldown = kLt[idx].cd;
        }
        else if (in.ledgetechTiming == kLtTimeTimed && cpuGndAct && in.outward != 0.0f)
        {
            // Auto re-space CPU back to its calibrated edgeguard anchor if pushed away during Timed reps.
            float baseInset = in.ledgetechInset > 0.5f ? in.ledgetechInset
                                                       : ledgetechInitialInwardOffset(in.cpuFtKind, atk);
            float inset = clampf(baseInset + i2f(in.spacingOffset), 2.0f, 20.0f);
            float anchorX = in.ledgeX - in.outward * inset;
            float err = anchorX - in.cpuX;
            if (math::absf(err) > 2.5f)
            {
                out.active = true;
                out.stickX = clampf(err * 0.25f, -0.65f, 0.65f);
            }
            else if (in.cpuLr * in.outward < 0.0f)
            {
                out.active = true;
                out.stickX = in.outward * 0.45f;
            }
        }
    }
#pragma dont_inline reset

    static void stepEdgeguardDefCpu(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out,
                                    float absDx, float toward, bool cpuGndAct)
    {
        if (in.edgeguardRole != kEgRoleDefense || in.outward == 0.0f) return;
        float cpuOutFromLedge = (in.cpuX - in.ledgeX) * in.outward;
        bool cpuOffstage = in.cpuAir && (cpuOutFromLedge > 1.0f || in.cpuY < in.ledgeY - 4.0f);
        u8 style = in.edgeguardCpuGuard;
        if (style < kEgCpuHoldLedge || style >= kEgCpuGuardCount) style = kEgCpuSmashLedge;

        // Whenever CPU is offstage and finished (or knocked off), yield cleanly to extraPPlusRecovery.
        if ((st.flags & kCpuFlagDone) != 0u)
        {
            if (cpuOffstage) return;
            if (cpuGndAct && in.hmnHitstun == 0)
            {
                st.flags &= static_cast<u8>(~kCpuFlagDone);
                cpuResetPhase(st, 16, false);
            }
            return;
        }
        if (cpuOffstage && st.phase == 0)
        {
            return;
        }

        if (style == kEgCpuHoldLedge)
        {
            // Style 1: Grab ledge to edgehog; Ledge Roll on timing when P1 nears ledge height.
            if (st.phase == 0)
            {
                out.active = true;
                if (in.cpuStatus == game::kStatusCliffCatch || in.cpuStatus == game::kStatusCliffWait)
                {
                    cpuSetPhase(st, 1);
                }
                else
                {
                    out.stickX = in.cpuAir ? -in.outward : in.outward;
                }
                return;
            }
            if (st.phase == 1)
            {
                if (in.cpuStatus != game::kStatusCliffCatch && in.cpuStatus != game::kStatusCliffWait)
                {
                    st.flags |= kCpuFlagDone;
                    return;
                }
                out.active = true;
                st.timer++;
                bool hmnNearLedge = math::absf(in.hmnX - in.ledgeX) <= 18.0f
                                    && in.hmnY >= in.ledgeY - 12.0f && in.hmnY <= in.ledgeY + 14.0f;
                if (in.cpuStatus == game::kStatusCliffWait && ((st.timer >= 8 && hmnNearLedge) || st.timer >= 110))
                {
                    cpuEmit(out, cpu::button::kGuard, 0.0f, 0.0f);
                    st.flags |= kCpuFlagDone;
                }
                return;
            }
            return;
        }

        if (style == kEgCpuAerial)
        {
            // Style 3: Run offstage when P1 approaches mid/low, throw Bair/Fair/Dair, then hand off to recovery.
            if (st.phase == 0)
            {
                bool hmnInRange = math::absf(in.hmnX - in.ledgeX) <= 32.0f
                                  && in.hmnY >= in.ledgeY - 36.0f && in.hmnY <= in.ledgeY + 18.0f;
                if (cpuGndAct && in.hmnHitstun == 0 && hmnInRange)
                {
                    out.active = true;
                    out.stickX = in.outward;
                    cpuSetPhase(st, 1);
                }
                else if (cpuGndAct)
                {
                    float anchorX = in.ledgeX - in.outward * 8.0f;
                    float err = anchorX - in.cpuX;
                    if (math::absf(err) > 2.5f) { out.active = true; out.stickX = clampf(err * 0.25f, -0.65f, 0.65f); }
                    else if (in.cpuLr * in.outward < 0.0f) { out.active = true; out.stickX = in.outward * 0.45f; }
                }
                return;
            }
            if (st.phase == 1)
            {
                out.active = true;
                out.stickX = in.outward;
                st.timer++;
                if (in.cpuAir) cpuSetPhase(st, 2);
                else if (st.timer >= 18) cpuResetPhase(st, 10, false);
                return;
            }
            if (st.phase == 2)
            {
                out.active = true;
                st.timer++;
                if ((absDx <= 15.0f && math::absf(in.hmnY - in.cpuY) <= 18.0f) || st.timer >= 12)
                {
                    if (in.hmnY < in.cpuY - 8.0f) cpuCStick(out, 0.0f, -1.0f);
                    else emitAirAtk(out, (toward * in.cpuLr < 0.0f) ? 4 : 0, in.cpuLr);
                    st.flags |= kCpuFlagDone;
                }
                else
                {
                    out.stickX = stickDivClamp(in.hmnX - in.cpuX, 8.0f, 1.0f);
                }
                return;
            }
            return;
        }

        if (tickCooldown(st)) return;

        if (style == kEgCpuStageControl)
        {
            // Style 4: Hold center-to-ledge spacing; punish high recovery onstage, cover low ledge re-entry.
            bool hmnOverStage = (in.hmnX - in.ledgeX) * in.outward <= 2.0f;
            if (cpuGndAct && in.hmnHitstun == 0)
            {
                if (hmnOverStage && in.hmnY > in.ledgeY + 12.0f && absDx <= 18.0f)
                {
                    out.active = true;
                    cpuEmit(out, cpu::button::kJump, stickDivClamp(in.hmnX - in.cpuX, 10.0f, 0.8f), 0.0f);
                    st.cooldown = 24;
                    return;
                }
                if (absDx <= 15.0f && in.hmnY >= in.ledgeY - 8.0f && in.hmnY <= in.ledgeY + 14.0f)
                {
                    out.active = true;
                    if (cpuFaceTarget(in, toward, out)) return;
                    if (in.hmnY < in.ledgeY + 4.0f) emitScaled(out, kBtnAtk, toward, 0, -11); // D-Tilt
                    else emitScaled(out, kBtnCStk, toward, 20, 0); // F-Smash
                    st.cooldown = 22;
                    return;
                }
                float anchorX = in.ledgeX - in.outward * 14.0f;
                float err = anchorX - in.cpuX;
                if (math::absf(err) > 2.5f) { out.active = true; out.stickX = clampf(err * 0.25f, -0.7f, 0.7f); }
                else if (in.cpuLr * in.outward < 0.0f) { out.active = true; out.stickX = in.outward * 0.45f; }
            }
            else if (in.cpuAir && !cpuOffstage && in.cpuCanAct && in.hmnY > in.cpuY + 4.0f && absDx <= 16.0f)
            {
                out.active = true;
                cpuCStick(out, 0.0f, 1.0f); // U-Air
                st.cooldown = 18;
            }
            return;
        }

        // Style 2: Smash at Ledge (smart trigger: linear + tether reel-in + Up-B approach).
        float predX = in.hmnX + in.hmnVx * 10.0f;
        float predY = in.hmnY + in.hmnVy * 10.0f;
        bool tetherTrig = in.hmnStatus == game::kStatusAirLassoRewind
                          || (in.hmnStatus == game::kStatusAirLassoHang && in.hmnY >= in.ledgeY - 40.0f);
        bool upBTrig = isRecoveryApproachStatus(in.hmnStatus, in.hmnFtKind)
                       && math::absf(in.hmnX - in.ledgeX) <= 26.0f && in.hmnY >= in.ledgeY - 34.0f
                       && in.hmnY <= in.ledgeY + 14.0f;
        bool inBox = tetherTrig || upBTrig
                     || (math::absf(predX - in.cpuX) <= 14.0f && predY >= in.cpuY - 16.0f && predY <= in.cpuY + 18.0f)
                     || (absDx <= 13.0f && in.hmnY >= in.cpuY - 16.0f && in.hmnY <= in.cpuY + 18.0f);
        if (cpuGndAct && inBox && in.hmnHitstun == 0)
        {
            out.active = true;
            if (cpuFaceTarget(in, toward, out)) return;
            if (in.hmnY < in.ledgeY - 4.0f) emitScaled(out, kBtnCStk, toward, 0, -20); // D-Smash
            else emitScaled(out, kBtnCStk, toward, 20, 0); // F-Smash
            st.cooldown = 26;
        }
        else if (cpuGndAct)
        {
            float anchorX = in.ledgeX - in.outward * 6.5f;
            float err = anchorX - in.cpuX;
            if (math::absf(err) > 2.5f) { out.active = true; out.stickX = clampf(err * 0.25f, -0.65f, 0.65f); }
            else if (in.cpuLr * in.outward < 0.0f) { out.active = true; out.stickX = in.outward * 0.45f; }
        }
    }

    void stepScenarioCpu(const ScenarioCpuInput& in, ScenarioCpuState& st, ScenarioCpuOutput& out)
    {
        memset(&out, 0, sizeof(out));
        if (in.preset == kScenarioOff || in.hmnOutOfPlay || in.cpuOutOfPlay)
        {
            return;
        }

        float dx = in.hmnX - in.cpuX;
        float toward = dx >= 0.0f ? 1.0f : -1.0f;
        float absDx = math::absf(dx);
        const bool cpuGndAct = !in.cpuAir && in.cpuCanAct;

        // Idle-input reset gate: keep CPU neutral until P1 releases stick/buttons
        // (Fox U-Throw -> U-Air still grabs on Phase 0 and gates the throw in Phase 1).
        bool bypassIdleGate = (in.preset == kScenarioMultiHitSdi
                               && (in.sdiRoutineId == kSdiRtFoxUthrow
                                   || (in.sdiRoutineId == kSdiRtAuto && in.multiHitMove == kMultiHitAuto
                                       && in.cpuFtKind == 0x06)))
                              || (in.preset == kScenarioEdgeguard && in.edgeguardRole == kEgRoleDefense)
                              || (in.preset == kScenarioSlideOff && in.hasPlatform
                                  && in.slideOffAttack != kSlideAtkOnPlatFtilt && in.cpuAir);
        if (in.idleGateActive && !bypassIdleGate)
        {
            out.active = true;
            return;
        }

        switch (in.preset)
        {
        case kScenarioEdgeguard:
            stepEdgeguardDefCpu(in, st, out, absDx, toward, cpuGndAct);
            break;

        case kScenarioMultiHitSdi:
            stepSdiCpu(in, st, out, dx, absDx, toward, cpuGndAct);
            break;

        case kScenarioLedgetech:
            stepLedgetechCpu(in, st, out, absDx, toward, cpuGndAct);
            break;

        case kScenarioShieldPressure:
        {
            if (in.shieldRole != kShieldRoleDefense) return;
            out.active = true;
            if (!in.shieldDefCpuCanAct)
            {
                // Defense FSM gates CPU execution to kSpDefAttack (calm in WaitShield / Windup / PunishWin / Resolved).
                st.phase = 0;
                st.timer = 0;
                st.cooldown = 0;
                st.delay = 0;
                st.flags = 0;
                return;
            }
            u8 defAtk = in.shieldDefAttack < 5 ? in.shieldDefAttack : static_cast<u8>(kShieldDefShfflNair);
            if (tickCooldown(st))
            {
                return;
            }
            if (st.phase == 0)
            {
                cpuSetPhase(st, 1);
            }
            if (defAtk == kShieldDefGetup)
            {
                if (in.cpuStatus == 0x4D || in.cpuStatus == 0x4E || in.cpuStatus == 0x50) emitAtkReset(st, out);
            }
            else if (defAtk <= kShieldDefShfflBair)
            {
                // Realistic late SHFFL Nair (0) / Dair (1) / Bair (2).
                if (st.phase == 1)
                {
                    if (!cpuGndAct) return;
                    if (absDx > 13.0f) { out.stickX = toward * 0.75f; return; }
                    float wantLr = defAtk == kShieldDefShfflBair ? -toward : toward;
                    if (in.cpuLr * wantLr < 0.0f) { out.stickX = wantLr * 0.45f; return; }
                    cpuEmit(out, cpu::button::kJump, toward * 0.45f, 0.0f);
                    st.flags = 0;
                    cpuSetPhase(st, 2);
                }
                else if (st.phase == 2)
                {
                    st.timer++;
                    out.stickX = stickDivClamp(dx, 10.0f, 0.75f);
                    if (in.cpuAir && ((in.cpuVy < 0.0f && in.cpuY <= in.hmnY + 13.0f) || st.timer >= 14))
                    {
                        if (defAtk == kShieldDefShfflNair) cpuEmit(out, cpu::button::kAttack, 0.0f, 0.0f);
                        else if (defAtk == kShieldDefShfflDair) cpuCStick(out, 0.0f, -1.0f);
                        else cpuCStick(out, -in.cpuLr, 0.0f);
                        cpuSetPhase(st, 3);
                    }
                    else if (!in.cpuAir && st.timer >= 10) cpuSetPhase(st, 1);
                }
                else
                {
                    if (!cpuTryFastfall(in, st, out, 0.0f)) out.stickX = stickDivClamp(dx, 12.0f, 0.50f);
                    if (cpuAirWaitEnd(st, in.cpuAir, 26, 22, true)) st.flags = 0;
                }
            }
            else
            {
                // Dash Attack
                if (!in.cpuAir)
                {
                    out.stickX = toward;
                    if (absDx <= 14.0f && (in.cpuStatus == 0x03 || in.cpuStatus == 0x04)) emitAtkReset(st, out);
                }
            }
            break;
        }

        case kScenarioShieldDrop:
        {
            if (in.shieldDropAttack >= kSdResOff) return;
            out.active = true;
            if (in.holdShieldWin && !in.cpuAir && cpuGndAct)
            {
                out.buttons = cpu::button::kGuard;
                return;
            }
            if (tickCooldown(st) || cpuWaitDelay(st, in.rng, 18, 22)) return;
            if (in.shieldDropAttack == kSdResOnPlatFtilt)
            {
                runGroundPoke(in, st, out, 1, absDx, toward);
                if (st.phase == 0) st.flags = 0u;
                return;
            }
            if (in.shieldDropAttack == kSdResOnPlatDair)
            {
                if (st.phase == 1)
                {
                    if (!cpuGndAct) return;
                    if (cpuApproachOrFace(in, absDx, toward, 8.5f, 0.70f, true, out)) return;
                    cpuEmit(out, cpu::button::kJump, toward * 0.45f, 0.0f);
                    st.flags = 0;
                    cpuSetPhase(st, 2);
                }
                else if (st.phase == 2)
                {
                    st.timer++;
                    if (in.cpuAir)
                    {
                        cpuCStick(out, 0.0f, -1.0f);
                        cpuSetPhase(st, 3);
                    }
                    else if (st.timer >= 10) cpuSetPhase(st, 1);
                    else out.stickX = toward * 0.45f;
                }
                else
                {
                    // Avoid stickY=-1 fastfall on platforms so CPU lands on shield instead of dropping through.
                    if (in.cpuAir) out.stickX = stickDivClamp(dx, 8.0f, 0.85f);
                    else if (cpuGndAct) cpuResetPhase(st, 24, true);
                }
                return;
            }
            if (in.shieldDropAttack == kSdResBelowUtilt || in.shieldDropAttack == kSdResBelowUsmash)
            {
                if (!cpuGndAct) return;
                float reach = in.shieldDropAttack == kSdResBelowUtilt ? 6.5f : 7.0f;
                if (cpuApproachOrFace(in, absDx, toward, reach, 0.65f, false, out)) return;
                if (in.shieldDropAttack == kSdResBelowUtilt)
                {
                    emitScaled(out, kBtnAtk, toward, 0, 11);
                    cpuResetPhase(st, 30, true);
                }
                else
                {
                    emitScaled(out, kBtnCStk, toward, 0, 20);
                    cpuResetPhase(st, 34, true);
                }
                st.flags = 0u;
                return;
            }
            // Height-matched Below U-Air (0) or Below SHFFL (1) from floor under platform.
            float platY = in.targetPlatY > 1.0f ? in.targetPlatY : in.hmnY;
            float dy = platY - in.cpuY;
            if (st.phase == 1)
            {
                if (!cpuGndAct) return;
                if (cpuApproachOrFace(in, absDx, toward, 11.0f, 0.65f, false, out)) return;
                cpuEmit(out, cpu::button::kJump, stickDivClamp(dx, 14.0f, 0.55f), 0.0f);
                st.flags = 0;
                cpuSetPhase(st, 2, 1);
            }
            else if (st.phase == 2)
            {
                st.timer++;
                float airX = stickDivClamp(dx, 10.0f, 0.85f);
                bool fullHop = in.shieldDropAttack == kSdResBelowUair || dy > 22.0f;
                if (!in.cpuAir)
                {
                    if (fullHop) cpuEmit(out, cpu::button::kJump, airX, 0.0f);
                    else out.stickX = airX;
                    if (st.timer >= 12) cpuSetPhase(st, 1);
                }
                else if (fullHop && st.timer < 5)
                {
                    cpuEmit(out, cpu::button::kJump, airX, 0.0f);
                }
                else if (dy > 38.0f && (st.flags & kCpuFlagUsedDj) == 0u && in.cpuVy < 0.8f
                         && in.cpuY < platY - 12.0f)
                {
                    st.flags |= kCpuFlagUsedDj;
                    cpuEmit(out, cpu::button::kJump, airX, 0.0f);
                }
                else if (in.cpuY >= platY - 14.0f || (st.timer >= 16 && in.cpuVy <= 0.3f))
                {
                    if (in.shieldDropAttack == kSdResBelowUair) cpuCStick(out, 0.0f, 1.0f);
                    else cpuEmit(out, cpu::button::kAttack, 0.0f, 0.0f);
                    cpuSetPhase(st, 3);
                }
                else out.stickX = airX;
            }
            else
            {
                if (!cpuTryFastfall(in, st, out, 0.0f)) out.stickX = stickDivClamp(dx, 10.0f, 0.70f);
                if (cpuAirWaitEnd(st, in.cpuAir, 32, 24, true)) st.flags = 0;
            }
            break;
        }

        case kScenarioSlideOff:
        {
            if (in.holdShieldWin && !in.cpuAir)
            {
                out.active = true;
                out.buttons = cpu::button::kGuard;
                return;
            }
            if (in.hasPlatform && in.slideOffAttack != kSlideAtkOnPlatFtilt)
            {
                out.active = true;
                if (tickCooldown(st)) return;
                float hopX = stickDivClamp(dx, 14.0f, 0.45f);
                if (st.phase == 0)
                {
                    if (in.cpuAir && !in.hmnAir && in.hmnHitstun == 0)
                    {
                        // Synced rep start: CPU spawned mid-jump below platform; swing after ~6f rise for ~11-14f hit.
                        st.flags = 0;
                        cpuSetPhase(st, 5, 1);
                        out.stickX = stickDivClamp(dx, 10.0f, 0.75f);
                        return;
                    }
                    if (cpuGndAct && !in.hmnAir && in.hmnHitstun == 0)
                    {
                        bool isFair = in.slideOffAttack == kSlideAtkUnderFair;
                        if (cpuApproachOrFace(in, absDx, toward, isFair ? 8.5f : 5.5f, 0.60f, isFair, out)) return;
                        cpuEmit(out, cpu::button::kJump, hopX, 0.0f);
                        st.flags = 0;
                        cpuSetPhase(st, (in.hmnY - in.cpuY) < 24.5f ? 4 : 1, 1);
                    }
                }
                else if (st.phase == 1 || st.phase == 4 || st.phase == 5)
                {
                    bool lowPlat = (st.phase == 4);
                    bool syncAir = (st.phase == 5);
                    st.timer++;
                    float airX = stickDivClamp(dx, 10.0f, 0.85f);
                    if (!in.cpuAir)
                    {
                        if (!lowPlat && !syncAir) cpuEmit(out, cpu::button::kJump, hopX, 0.0f);
                        else out.stickX = hopX;
                        if (st.timer >= 12) cpuResetPhase(st, 0, false);
                    }
                    else if (!lowPlat && !syncAir && st.timer < 5) cpuEmit(out, cpu::button::kJump, airX, 0.0f);
                    else if (syncAir
                                 ? ((st.timer >= 6
                                     && in.cpuY >= in.hmnY - (in.slideOffAttack == kSlideAtkUnderUair ? 11.0f : 9.0f))
                                    || st.timer >= 9)
                                 : (lowPlat
                                        ? ((st.timer >= 3
                                            && in.cpuY >= in.hmnY
                                                              - (in.slideOffAttack == kSlideAtkUnderUair ? 12.0f : 10.0f))
                                           || st.timer >= 6)
                                        : (in.cpuY >= in.hmnY
                                                          - (in.slideOffAttack == kSlideAtkUnderUair
                                                                 ? (in.cpuVy > 2.2f ? 24.0f : 13.0f)
                                                                 : 9.0f)
                                           || (st.timer >= 16 && in.cpuVy <= 0.4f))))
                    {
                        emitAirAtk(out, in.slideOffAttack == kSlideAtkUnderFair ? 1
                                            : (in.slideOffAttack == kSlideAtkUnderNair ? 0 : 2),
                                   in.cpuLr);
                        cpuSetPhase(st, 2);
                    }
                    else out.stickX = airX;
                }
                else
                {
                    if (!cpuTryFastfall(in, st, out, -0.05f)) out.stickX = stickDivClamp(dx, 8.0f, 1.0f);
                    if (cpuAirWaitEnd(st, in.cpuAir, 30, 28, false)) st.flags = 0;
                }
                return;
            }
            bool repeatS3 = !in.cpuAir && in.cpuStatus == game::kStatusAttackS3 && (in.lastButtons & cpu::button::kAttack) == 0;
            if (repeatS3 || (!tickCooldown(st) && cpuGndAct && !in.hmnAir && absDx < 22.0f && in.hmnHitstun == 0))
            {
                out.active = true;
                if (!repeatS3 && cpuApproachOrFace(in, absDx, toward, 9.5f, 0.60f, true, out)) return;
                emitScaled(out, kBtnAtk, toward, 13, -5);
                if (!repeatS3) st.cooldown = 34;
            }
            break;
        }

        case kScenarioGrabDefense:
        {
            if (in.grabAction == kGrabActStand) return;
            out.active = true;
            bool holdingHmn = isCaptureHoldStatus(in.hmnStatus) || in.cpuStatus == game::kStatusCatchPull
                              || in.cpuStatus == game::kStatusCatchDashPull || in.cpuStatus == game::kStatusCatchWait
                              || in.cpuStatus == game::kStatusCatchAttack;
            if (holdingHmn)
            {
                if (st.phase != 2)
                {
                    st.phase = 2;
                    st.timer = 0;
                    st.resolvedThrow = in.grabAction == kGrabActRandThrow
                                           ? static_cast<u8>(kGrabActFThrow + (in.rng & 3u))
                                           : in.grabAction;
                    u8 mix = in.grabMixup == kGrabMixRandom ? static_cast<u8>((in.rng >> 2) % 3u) : in.grabMixup;
                    st.pummelLeft = mix == kGrabMixPummel ? static_cast<u8>(1u + ((in.rng >> 4) & 1u)) : 0u;
                    st.holdDelay = mix == kGrabMixHold ? static_cast<u8>(10u + ((in.rng >> 5) % 15u)) : 2u;
                }
                else if (st.timer < 255) st.timer++;
                if (in.grabAction != kGrabActRandThrow) st.resolvedThrow = in.grabAction;
                if (in.grabAction != kGrabActHold)
                {
                    if (in.cpuStatus == game::kStatusCatchAttack)
                    {
                        if ((st.flags & 1u) == 0u)
                        {
                            if (st.pummelLeft > 0u) st.pummelLeft--;
                            st.flags |= 1u;
                            st.timer = 0;
                        }
                    }
                    else
                    {
                        st.flags &= static_cast<u8>(~1u);
                        if (in.cpuStatus == game::kStatusCatchWait)
                        {
                            if (st.pummelLeft > 0u && st.timer >= 2u)
                            {
                                out.buttons = cpu::button::kAttack;
                            }
                            else if (st.timer >= st.holdDelay)
                            {
                                if (st.resolvedThrow == kGrabActFThrow) out.stickX = in.cpuLr;
                                else if (st.resolvedThrow == kGrabActBThrow) out.stickX = -in.cpuLr;
                                else out.stickY = st.resolvedThrow == kGrabActUThrow ? 1.0f : -1.0f;
                            }
                        }
                    }
                }
                return;
            }
            if (st.phase == 2) { st.phase = 0; st.delay = 0; st.cooldown = 30; st.flags = 0; return; }
            if (tickCooldown(st) || cpuWaitDelay(st, in.rng, 10, 14)) return;
            // Heavy/wide-pushbox fighters (DK, Bowser, Ganondorf, Charizard, Dedede, Ike, ROB, Giga Bowser)
            // physically stop at 10..13u pushbox contact; also grab if stalled at contact for >= 16f.
            float grabRange = 8.5f;
            {
                static const u8 kHeavyGrab[8] = {0x01, 0x0B, 0x14, 0x1D, 0x20, 0x22, 0x23, 0x30};
                for (int hi = 0; hi < 8; hi++)
                {
                    if (in.cpuFtKind == kHeavyGrab[hi])
                    {
                        grabRange = 13.5f;
                        break;
                    }
                }
            }
            bool stallGrab = (absDx <= grabRange + 5.5f && st.timer >= 16u && (in.cpuLr * toward) >= 0.0f);
            if (cpuGndAct && (stallGrab || !cpuApproachOrFace(in, absDx, toward, grabRange, 0.65f, true, out)))
            {
                out.buttons = cpu::button::kAttack | cpu::button::kGuard;
                out.stickX = 0.0f;
                st.timer = 0;
                st.cooldown = 20;
            }
            else if (cpuGndAct && absDx <= grabRange + 5.5f && st.timer < 30u)
            {
                st.timer++;
            }
            else
            {
                st.timer = 0;
            }
            break;
        }

        case kScenarioCrouchCancel:
        {
            out.active = true;
            if (tickCooldown(st)) return;
            u8 baseD = in.ccRandomDelay != 0u ? 10u : 14u;
            u8 spanD = in.ccRandomDelay != 0u ? 29u : 3u;
            if (cpuWaitDelay(st, in.rng, baseD, spanD)) return;

            u8 atk = in.ccResolvedAtk;
            // Grab branch (CC vs Grab): close in and grab; if grab connects, throw after brief beat.
            if (atk == kCcResGrab)
            {
                if (in.cpuStatus == game::kStatusCatchWait || in.cpuStatus == game::kStatusCatchPull)
                {
                    st.timer++;
                    if (st.timer >= 8)
                    {
                        out.stickX = toward;
                        cpuResetPhase(st, 30, true);
                        st.flags = 0u;
                    }
                    break;
                }
                if (cpuGndAct && !cpuApproachOrFace(in, absDx, toward, 7.8f, 0.78f, true, out))
                {
                    out.buttons = cpu::button::kAttack | cpu::button::kGuard;
                    cpuResetPhase(st, 28, true);
                    st.flags = 0u;
                }
                break;
            }

            // Dash Attack branch: dash in from mid/dash-in distance with fighter-aware initial reach,
            // 1f velocity lead, and lower-bound guard so long-lunge DAs (Marth, Roy, Ike, etc.)
            // reliably connect on crouching P1 instead of sliding behind them.
            if (atk == kCcResDash)
            {
                if (!in.cpuAir)
                {
                    float initTrig = 15.0f;
                    float initMin = 8.5f;
                    if (in.cpuFtKind == 0x11 || in.cpuFtKind == 0x27 || in.cpuFtKind == 0x22
                        || in.cpuFtKind == 0x09 || in.cpuFtKind == 0x2F || in.cpuFtKind == 0x18
                        || in.cpuFtKind == 0x2E)
                    {
                        // Long-lunge / sweeping Dash Attacks (Marth, Roy, Ike, Falcon, Sonic, ZSS, Snake).
                        initTrig = 21.5f;
                        initMin = 12.0f;
                    }
                    else if (in.cpuFtKind == 0x06 || in.cpuFtKind == 0x13 || in.cpuFtKind == 0x2C
                             || in.cpuFtKind == 0x0E || in.cpuFtKind == 0x02 || in.cpuFtKind == 0x29
                             || in.cpuFtKind == 0x01 || in.cpuFtKind == 0x0B || in.cpuFtKind == 0x20
                             || in.cpuFtKind == 0x1D)
                    {
                        // Mid-lunge Dash Attacks (spacies, Sheik, Links, heavies).
                        initTrig = 18.0f;
                        initMin = 10.0f;
                    }
                    float triggerDist = in.ccAttackReach > 0.5f ? in.ccAttackReach : initTrig;
                    float minDist = in.ccAttackMinReach > 0.5f ? in.ccAttackMinReach : initMin;
                    if (in.cpuStatus == game::kStatusDash || in.cpuStatus == game::kStatusRun)
                    {
                        float leadTrigger = triggerDist + math::absf(in.cpuVx);
                        if (in.cpuLr * toward > 0.0f && absDx <= leadTrigger && absDx >= minDist * 0.75f)
                        {
                            emitAtkReset(st, out);
                            st.flags = 0u;
                        }
                        else if (in.cpuLr * toward > 0.0f && absDx < minDist * 0.75f)
                        {
                            out.stickX = -toward * 0.70f;
                        }
                        else
                        {
                            out.stickX = toward;
                        }
                    }
                    else if (cpuGndAct)
                    {
                        if (absDx < minDist)
                        {
                            out.stickX = -toward * 0.70f;
                        }
                        else
                        {
                            out.stickX = toward;
                        }
                    }
                }
                break;
            }

            // SHFFL Aerial branch (Nair / Fair): short-hop toward P1, swing low, fastfall.
            if (atk == kCcResShfflNair || atk == kCcResShfflFair)
            {
                if (st.phase == 1)
                {
                    if (cpuGndAct && !cpuApproachOrFace(in, absDx, toward, 15.0f, 0.85f, true, out))
                    {
                        out.buttons = cpu::button::kJump;
                        out.stickX = toward * 0.75f;
                        st.phase = 2;
                        st.timer = 0;
                        st.flags = 0u;
                    }
                }
                else if (st.phase == 2)
                {
                    st.timer++;
                    out.stickX = toward * 0.7f;
                    if (in.cpuAir && (in.cpuVy <= 0.45f || st.timer >= 7))
                    {
                        out.buttons = cpu::button::kAttack;
                        if (atk == kCcResShfflFair) out.stickX = toward;
                        else out.stickX = 0.0f;
                        st.phase = 3;
                        st.timer = 0;
                    }
                    else if (!in.cpuAir && st.timer >= 14)
                    {
                        cpuResetPhase(st, 16, true);
                        st.flags = 0u;
                    }
                }
                else
                {
                    st.timer++;
                    if (in.cpuAir && in.cpuVy < 0.0f && (st.flags & kCpuFlagFastfell) == 0u)
                    {
                        out.stickY = -1.0f;
                        st.flags |= kCpuFlagFastfell;
                    }
                    if (!in.cpuAir || st.timer >= 28)
                    {
                        cpuResetPhase(st, 22, true);
                        st.flags = 0u;
                    }
                }
                break;
            }

            // Grounded pokes: Jab (0), D-Tilt (1), F-Tilt (2).
            // In P+ 3.2.1b, pressing A during Dash/Run/RunBrake (0x03/0x04/0x05) always
            // produces AttackDash (0x26). Run-Up pokes crouch-cancel Run -> RunBrake -> Squat
            // (0x04 -> 0x05 -> 0x11 via Dash Cancel v3.1) before emitting the poke.
            float defaultReach = (atk == kCcResJab) ? 8.5f : 11.2f;
            float reach = in.ccAttackReach > 0.5f ? in.ccAttackReach : defaultReach;
            bool isTurn = (in.cpuStatus == game::kStatusTurn || in.cpuStatus == game::kStatusTurnDash
                           || in.cpuStatus == game::kStatusTurnRun);
            bool isSquat = (in.cpuStatus == game::kStatusSquat || in.cpuStatus == game::kStatusSquatWait
                            || in.cpuStatus == game::kStatusSquatRv);
            if (in.cpuStatus == game::kStatusDash)
            {
                if (absDx > reach && in.cpuLr * toward > 0.0f)
                {
                    out.stickX = toward * 0.90f;
                }
                // If already inside reach during un-cancellable initial Dash, release X to Wait.
            }
            else if (in.cpuStatus == game::kStatusRun)
            {
                float brakeDist = reach + math::absf(in.cpuVx) * 3.5f;
                if (absDx > brakeDist || in.cpuLr * toward <= 0.0f)
                {
                    out.stickX = toward * 0.90f;
                }
                else
                {
                    out.stickX = 0.0f;
                    out.stickY = -0.80f;
                }
            }
            else if (in.cpuStatus == game::kStatusRunBrake)
            {
                out.stickX = 0.0f;
                out.stickY = -0.80f;
            }
            else if (!isTurn && (isSquat || cpuGndAct))
            {
                float walkSpd = (in.ccPreset == kCcSitRunUp && (absDx - reach) >= 10.0f) ? 0.90f : 0.70f;
                if (!isSquat && absDx > reach)
                {
                    cpuApproachOrFace(in, absDx, toward, reach, walkSpd, true, out);
                }
                else if (cpuFaceTarget(in, toward, out))
                {
                    out.stickY = 0.0f;
                }
                else
                {
                    out.buttons = cpu::button::kAttack;
                    if (atk == kCcResDTilt) out.stickY = -0.70f;
                    else if (atk == kCcResFTilt) { out.stickX = toward * 0.60f; out.stickY = -0.25f; }
                    cpuResetPhase(st, 26, true);
                    st.flags = 0u;
                }
            }
            break;
        }

        default:
            break;
        }
    }

}
}
