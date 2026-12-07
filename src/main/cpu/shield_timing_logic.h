#pragma once

#include <string.h>
#include <types.h>

#include "main/cpu/cpu_settings.h"
#include "main/game/status_ids.h"

namespace tm {
namespace cpu {
    enum {
        // Safety cap (in post-shieldstun hold frames) so an infinite loop move
        // such as Attack100 never locks the CPU in shield indefinitely.
        kFullMoveMaxHold = 60,
        // Small fixed-size cache of live weapon/item velocity samples for
        // 2-frame discrete acceleration prediction in Perfect Shield.
        kProjectileCacheSize = 16
    };

    static const float kFullMoveMaxDistSq = 45.0f * 45.0f;
    // Reject velocity deltas larger than smooth gravity/boomerang curvature
    // (e.g. ground bounces, wall reflections, or teleports).
    static const float kProjectileMaxSmoothAccelSq = 0.65f * 0.65f;

    struct ProjectileMotionSample {
        u32 taskId;
        s32 frame;
        float vx;
        float vy;
        float dvx;
        float dvy;
        u8 used;
    };

    struct ProjectileMotionCache {
        s32 lastFrame;
        u8 hasLastFrame;
        ProjectileMotionSample entries[kProjectileCacheSize];
    };

    inline void resetProjectileMotionCache(ProjectileMotionCache& cache)
    {
        memset(&cache, 0, sizeof(cache));
    }

    // Predicts next-frame projectile displacement (v[t+1] = v[t] + dv) from
    // consecutive per-task velocity samples so parabolic/arcing projectiles
    // (turnips, pills, bombs, boomerangs) match Brawl's discrete Euler step
    // while straight-line projectiles (dv == 0) stay bit-for-bit identical.
    // Idempotent when queried multiple times on the same (taskId, frame), and
    // resets cleanly on frame rollback (savestate load / match restart).
    inline void predictProjectileVelocity(ProjectileMotionCache& cache, u32 taskId, s32 frame, float vx, float vy,
                                          float& outVx, float& outVy)
    {
        if (cache.hasLastFrame != 0 && frame < cache.lastFrame)
        {
            resetProjectileMotionCache(cache);
        }
        cache.lastFrame = frame;
        cache.hasLastFrame = 1;

        int slot = -1;
        int freeSlot = -1;
        int oldestSlot = 0;
        for (int i = 0; i < kProjectileCacheSize; i++)
        {
            const ProjectileMotionSample& e = cache.entries[i];
            if (e.used != 0)
            {
                if (e.taskId == taskId)
                {
                    slot = i;
                    break;
                }
                if (cache.entries[oldestSlot].used != 0 && e.frame < cache.entries[oldestSlot].frame)
                {
                    oldestSlot = i;
                }
            }
            else if (freeSlot < 0)
            {
                freeSlot = i;
            }
        }

        if (slot >= 0)
        {
            ProjectileMotionSample& e = cache.entries[slot];
            if (e.frame == frame)
            {
                outVx = e.vx + e.dvx;
                outVy = e.vy + e.dvy;
                return;
            }
            if (frame == e.frame + 1)
            {
                float dvx = vx - e.vx;
                float dvy = vy - e.vy;
                if (dvx * dvx + dvy * dvy <= kProjectileMaxSmoothAccelSq)
                {
                    e.dvx = dvx;
                    e.dvy = dvy;
                }
                else
                {
                    e.dvx = 0.0f;
                    e.dvy = 0.0f;
                }
            }
            else
            {
                e.dvx = 0.0f;
                e.dvy = 0.0f;
            }
            e.vx = vx;
            e.vy = vy;
            e.frame = frame;
            outVx = vx + e.dvx;
            outVy = vy + e.dvy;
            return;
        }

        int dst = freeSlot >= 0 ? freeSlot : oldestSlot;
        ProjectileMotionSample& e = cache.entries[dst];
        e.taskId = taskId;
        e.frame = frame;
        e.vx = vx;
        e.vy = vy;
        e.dvx = 0.0f;
        e.dvy = 0.0f;
        e.used = 1;
        outVx = vx;
        outVy = vy;
    }

    // Swept segment-vs-circle intersection from (nowX, nowY) across one predicted
    // step (predVx, predVy) against a shield bubble of radius bubbleR + hitboxR.
    inline bool predictProjectileThreatensCircle(float nowX, float nowY, float predVx, float predVy, float hitboxR,
                                                 float bubbleX, float bubbleY, float bubbleR)
    {
        float fx = nowX - bubbleX;
        float fy = nowY - bubbleY;
        float len2 = predVx * predVx + predVy * predVy;
        float t = 0.0f;
        if (len2 > 1e-6f)
        {
            t = -(fx * predVx + fy * predVy) / len2;
            if (t < 0.0f)
            {
                t = 0.0f;
            }
            else if (t > 1.0f)
            {
                t = 1.0f;
            }
        }
        float px = nowX + t * predVx - bubbleX;
        float py = nowY + t * predVy - bubbleY;
        float r = bubbleR + hitboxR;
        return px * px + py * py <= r * r;
    }

    // Statuses from which a fighter can deliver an active melee / special hit
    // on shield (used to avoid latching onto an unrelated status on projectile
    // block).
    inline bool isAttackerMoveStatus(int st)
    {
        return (st >= game::kStatusAttack && st <= game::kStatusAttackAirFirst)
               || (st >= game::kStatusSpecialN && st < game::kStatusFinal);
    }

    struct ShieldHoldInput {
        u8 shieldTiming;
        bool attackerReadable;
        int latchedStatus;
        int attackerStatus;
        int attackerHitstun;
        bool attackerDamageHitlag;
        bool attackerCanAct;
        bool attackerHasMoreHits;
        float distSq;
        u8 holdFrames;
    };

    // Decides whether a shielding CPU that just became actionable out of
    // shieldstun should keep holding shield for the next hit of an ongoing
    // multi-hit move instead of firing its OoS counter in the first gap.
    inline bool shouldHoldFullMoveShield(const ShieldHoldInput& in)
    {
        if (in.shieldTiming != kShieldTimingFullMove || !in.attackerReadable || in.latchedStatus < 0)
        {
            return false;
        }
        if (in.holdFrames >= kFullMoveMaxHold || !(in.distSq >= 0.0f && in.distSq <= kFullMoveMaxDistSq))
        {
            return false;
        }
        if (in.attackerStatus != in.latchedStatus || !isAttackerMoveStatus(in.attackerStatus))
        {
            return false;
        }
        if (in.attackerHitstun > 0 || in.attackerDamageHitlag || in.attackerCanAct)
        {
            return false;
        }
        return in.attackerHasMoreHits;
    }
}
}
