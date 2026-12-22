// Host unit tests for CPU AI, Perfect Shield projectile prediction, wall/ceil
// tech lockout handling, recording-slot cancellation invariants, and full
// 45-fighter P+ 3.2.1b recovery + Counter Action roster coverage.
#define TM_CPU_BRAIN_PURE_ONLY 1
#include <math.h>
#include <string.h>

#include "extra/pplus_recovery_core.h"
#include "host/test.h"
#include "main/cpu/actions.h"
#include "main/cpu/brain.h"
#include "main/cpu/cpu_settings.h"
#include "main/cpu/di_logic.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/nana_throw_core.h"
#include "main/cpu/shield_timing_logic.h"
#include "main/cpu/tech_logic.h"
#include "main/game/status_ids.h"
#include "main/record/slots.h"

using namespace tm;
using namespace tm::cpu;
using namespace tm::extra;

namespace {
    // All 45 playable Project+ 3.2.1b fighter kinds across 0x00..0x31
    // (including 0x10 Nana, 0x1B Diddy Kong, 0x26 Mewtwo, 0x27 Roy,
    // 0x2D Knuckles, 0x30 Giga Bowser, 0x31 Wario-Man).
    static const int kAll45FighterKinds[] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1D, 0x1E, 0x1F, 0x20,
        0x21, 0x22, 0x23, 0x25, 0x26, 0x27, 0x29, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31
    };

    static const int kUnusedBrawlKinds[] = {0x1C, 0x24, 0x28, 0x2A, 0x2B};

    RecoveryInput makeRecoveryIn(int ftKind, float x, float y, bool jumpsLeft)
    {
        RecoveryInput in;
        memset(&in, 0, sizeof(in));
        in.ftKind = ftKind;
        in.status = game::kStatusFall;
        in.subaction = -1;
        in.x = x;
        in.y = y;
        in.lr = x < 0.0f ? 1.0f : -1.0f;
        in.ledgeX = x < 0.0f ? -68.4f : 68.4f;
        in.ledgeY = 0.0f;
        in.ledgeDir = x < 0.0f ? 1.0f : -1.0f;
        in.stageLeftX = -68.4f;
        in.stageRightX = 68.4f;
        in.stageY = 0.0f;
        in.blastBottom = -140.0f;
        in.air = true;
        in.canAct = true;
        in.jumpsLeft = jumpsLeft;
        in.numJumps = jumpsLeft ? 1 : 0;
        in.floorBelow = false;
        in.yDistFloor = -1.0f;
        return in;
    }
}

// ---- 1. Recording slot playSlot preservation vs genuine cancellation --------

TEST(cpu_ai_hardening, recording_slot_preservation_vs_interruption_cancellation)
{
    // Attacker hitlag (damageHitlag == false) while playing a recording slot
    // must NOT trigger newHit or cancel playSlot.
    CHECK(!cpuNewHitTriggered(false, true, false, 6, 0, false, false, game::kStatusAttackS4, 0, 0,
                              game::kStatusAttackS4, 0, 0, false));

    // Raising or holding an unhit shield (Guard_On / Guard) must NOT trigger newHit.
    CHECK(!cpuNewHitTriggered(false, true, false, 0, 0, false, false, game::kStatusGuardOn, 0, 0,
                              game::kStatusWait, 0, 0, false));
    CHECK(!cpuNewHitTriggered(false, true, false, 0, 0, false, false, game::kStatusGuard, 0, 0,
                              game::kStatusGuardOn, 0, 0, false));

    // Decaying hitlag / hitstun on consecutive frames without a fresh hit must NOT re-trigger.
    CHECK(!cpuNewHitTriggered(false, true, true, 4, 5, true, false, game::kStatusDamageFly, 0, 0,
                              game::kStatusDamageFly, 18, 19, false));

    // Armor (noReaction == true) suppresses victim damage hitlag without hitstun gain.
    CHECK(!cpuNewHitTriggered(false, true, true, 5, 0, false, true, game::kStatusAttack, 0, 0,
                              game::kStatusAttack, 0, 0, false));

    // Genuine victim damage hit triggers newHit.
    CHECK(cpuNewHitTriggered(false, true, true, 7, 0, false, false, game::kStatusDamage, 0, 0,
                             game::kStatusWait, 12, 0, false));

    // Multi-hit refresh while already in damage hitlag triggers newHit.
    CHECK(cpuNewHitTriggered(false, true, true, 8, 4, true, false, game::kStatusDamageAir, 0, 0,
                             game::kStatusDamageAir, 15, 15, false));

    // Fresh shield hit into Guard_Damage triggers newHit, as does shieldstun refresh.
    CHECK(cpuNewHitTriggered(false, true, false, 5, 0, false, false, game::kStatusGuardDamage, 10, 0,
                             game::kStatusGuard, 0, 0, false));
    CHECK(cpuNewHitTriggered(false, true, false, 3, 4, false, false, game::kStatusGuardDamage, 12, 7,
                             game::kStatusGuardDamage, 0, 0, false));

    // Handed hit from recording playback always triggers newHit.
    CHECK(cpuNewHitTriggered(true, false, false, 0, 0, false, false, game::kStatusDamageFly, 0, 0,
                             game::kStatusWait, 20, 20, false));

    // Grabbed pummels do not trigger newHit; instead grab entry calls clearAction().
    CHECK(!cpuNewHitTriggered(false, true, true, 4, 0, false, false, game::kStatusCaptureDamage, 0, 0,
                              game::kStatusCaptureWait, 0, 0, true));

    // 5-arg resetActionState (used by Brain::clearAction on grab, clatter, slip,
    // and scenario preemption) always cancels playSlot = -1 alongside state/shield/ps.
    int state = 5; // kAfter
    bool shieldKind = true;
    int powershield = 3;
    int playSlot = 2;
    resetActionState(state, shieldKind, powershield, playSlot, 7); // kGrabbed
    CHECK_EQ(7, state);
    CHECK(!shieldKind);
    CHECK_EQ(0, powershield);
    CHECK_EQ(-1, playSlot);

    // 4-arg overload stays compatible.
    state = 5;
    shieldKind = true;
    powershield = 4;
    resetActionState(state, shieldKind, powershield, 1);
    CHECK_EQ(1, state);
    CHECK(!shieldKind);
    CHECK_EQ(0, powershield);
}

TEST(cpu_ai_hardening, airborne_counter_hitlag_and_hitstun_protected_from_recovery_abort)
{
    // Airborne kCounter with active hitlag or hitstun (e.g. On CPU Hit handover
    // from recording playback during Damage_Air) must remain protected from
    // offstage/airborne recovery abort so the scheduled counter action fires.
    CHECK(cpuCounterActiveWork(true, true, 6, 0, false, false, -1));
    CHECK(cpuCounterActiveWork(true, true, 0, 18, false, false, -1));
    CHECK(cpuCounterActiveWork(true, true, 4, 22, false, false, -1));

    // Grounded kCounter or active script/pending/playSlot stay protected.
    CHECK(cpuCounterActiveWork(true, false, 0, 0, false, false, -1));
    CHECK(cpuCounterActiveWork(true, true, 0, 0, true, false, -1));
    CHECK(cpuCounterActiveWork(true, true, 0, 0, false, true, -1));
    CHECK(cpuCounterActiveWork(true, true, 0, 0, false, false, 0));

    // Airborne kCounter with zero hitlag/hitstun and no active counter work may
    // yield to recovery routing (e.g. offstage tumble after counter finishes).
    CHECK(!cpuCounterActiveWork(true, true, 0, 0, false, false, -1));

    // Non-counter states are never marked as activeCounterWork.
    CHECK(!cpuCounterActiveWork(false, false, 8, 20, true, true, 1));
}

// ---- 2. Wall/ceiling tech, lockout, and StopWall/StopCeil bonk handling -----

TEST(cpu_ai_hardening, wall_and_ceil_tech_lockout_vs_bonk_classification)
{
    // Verify canonical P+ 3.2.1b Fighter::Status::Kind values.
    CHECK_EQ(0x47, static_cast<int>(game::kStatusDamageFlyReflectLr));
    CHECK_EQ(0x48, static_cast<int>(game::kStatusDamageFlyReflectU));
    CHECK_EQ(0x60, static_cast<int>(game::kStatusPassive));
    CHECK_EQ(0x61, static_cast<int>(game::kStatusPassiveFb));
    CHECK_EQ(0x62, static_cast<int>(game::kStatusPassiveWall));
    CHECK_EQ(0x63, static_cast<int>(game::kStatusPassiveWallJump));
    CHECK_EQ(0x64, static_cast<int>(game::kStatusPassiveCeil));
    CHECK_EQ(0x65, static_cast<int>(game::kStatusStopWall));
    CHECK_EQ(0x66, static_cast<int>(game::kStatusStopCeil));

    // Ground tech vs air wall/ceiling tech classification.
    CHECK(isGroundTechStatus(game::kStatusPassive));
    CHECK(isGroundTechStatus(game::kStatusPassiveFb));
    CHECK(!isGroundTechStatus(game::kStatusPassiveWall));
    CHECK(!isGroundTechStatus(game::kStatusPassiveWallJump));
    CHECK(!isGroundTechStatus(game::kStatusPassiveCeil));

    CHECK(isAirTechStatus(game::kStatusPassiveWall));
    CHECK(isAirTechStatus(game::kStatusPassiveWallJump));
    CHECK(isAirTechStatus(game::kStatusPassiveCeil));
    CHECK(!isAirTechStatus(game::kStatusPassive));
    CHECK(!isAirTechStatus(game::kStatusStopWall));
    CHECK(!isAirTechStatus(game::kStatusStopCeil));

    for (int s = game::kStatusPassive; s <= game::kStatusPassiveCeil; s++)
    {
        CHECK(isPassiveTechStatus(s));
        // Entering any tech animation is NEVER a completed counter action.
        CHECK(!counterActionStarted(s, false));
        CHECK(!counterActionStarted(s, true));
        // Hitstun dropping to 0 on tech entry must NOT trigger cpuJustOut().
        CHECK(!cpuJustOut(true, 18, 0, 0, s >= game::kStatusPassiveWall, s));
    }

    // Stop_Wall (0x65) and Stop_Ceil (0x66) are non-knockback movement bonks:
    // NOT passive techs, NOT missed-tech lockout impacts, and block cpuJustOut().
    CHECK(isWallOrCeilBonkStatus(game::kStatusStopWall));
    CHECK(isWallOrCeilBonkStatus(game::kStatusStopCeil));
    CHECK(!isPassiveTechStatus(game::kStatusStopWall));
    CHECK(!isPassiveTechStatus(game::kStatusStopCeil));
    CHECK(!isMissedTechImpactStatus(game::kStatusStopWall));
    CHECK(!isMissedTechImpactStatus(game::kStatusStopCeil));
    CHECK(!cpuJustOut(true, 5, 0, 0, false, game::kStatusStopWall));
    CHECK(!cpuJustOut(true, 5, 0, 0, true, game::kStatusStopCeil));

    // Missed tech impacts that trigger Tech Lockout: Down (floor),
    // Damage_Fly_Reflect_Lr (wall bounce), Damage_Fly_Reflect_U (ceiling bounce).
    CHECK(isMissedTechImpactStatus(game::kStatusDown));
    CHECK(isMissedTechImpactStatus(game::kStatusDamageFlyReflectLr));
    CHECK(isMissedTechImpactStatus(game::kStatusDamageFlyReflectU));
    CHECK(!isMissedTechImpactStatus(game::kStatusDamageFly));
    CHECK(!isMissedTechImpactStatus(game::kStatusDamageFall));

    // Earliest lockout lead and upward ceiling ECB padding.
    CHECK_EQ(15, techLeadForLockout(kLockoutEarliest, 5, 15));
    CHECK_EQ(5, techLeadForLockout(kLockoutLatest, 5, 15));
    CHECK(wallCeilRayPadY(2.5f) > 5.0f);
    CHECK_EQ(0.0f, wallCeilRayPadY(0.0f));
    CHECK_EQ(0.0f, wallCeilRayPadY(-3.0f));
}

// ---- 3. Perfect Shield parabolic projectile prediction & linear parity ------

TEST(cpu_ai_hardening, perfect_shield_parabolic_projectile_prediction_and_linear_parity)
{
    ProjectileMotionCache cache;
    resetProjectileMotionCache(cache);

    // 3a. Straight-line projectiles (Fox/Falco Laser, Samus Charge Shot):
    // dv == 0 -> predicted step is 100% identical to linear (vx, vy).
    {
        float x = -50.0f, y = 8.0f;
        const float vx = 4.5f, vy = 0.0f;
        const float bubX = 10.0f, bubY = 8.0f, bubR = 9.12f, hitR = 2.0f;
        int quadTrigger = -1;
        int linTrigger = -1;
        for (s32 f = 1; f <= 30; f++)
        {
            float pvx = 0.0f, pvy = 0.0f;
            predictProjectileVelocity(cache, 100u, f, vx, vy, pvx, pvy);
            CHECK(fabsf(pvx - vx) < 1e-6f);
            CHECK(fabsf(pvy - vy) < 1e-6f);
            if (quadTrigger < 0 && predictProjectileThreatensCircle(x, y, pvx, pvy, hitR, bubX, bubY, bubR))
            {
                quadTrigger = f;
            }
            if (linTrigger < 0 && predictProjectileThreatensCircle(x, y, vx, vy, hitR, bubX, bubY, bubR))
            {
                linTrigger = f;
            }
            x += vx;
            y += vy;
        }
        CHECK(quadTrigger > 0);
        CHECK_EQ(linTrigger, quadTrigger);
    }

    // 3b. Steeply arcing Peach Turnip / Link Bomb lob dropping onto the top of
    // the reflect bubble: discrete Euler step v[t+1] = v[t] + g, p[t+1] = p[t] + v[t+1].
    // Verify parabolic prediction matches true impact frame while linear misses late!
    {
        resetProjectileMotionCache(cache);
        const float g = -0.22f;
        const float bubX = 0.0f, bubY = 8.0f, bubR = 8.0f, hitR = 1.5f;
        // Arrange projectile at (0, 17.55) with vy = +0.05 on frame 2 (after vy = +0.27 on frame 1).
        // True next frame (frame 3): vy = -0.17 -> pos = 17.38 <= 8.0 + 8.0 + 1.5 = 17.50 (HIT!).
        // Linear on frame 2 predicts: 17.55 + 0.05 = 17.60 > 17.50 (MISSES LATE!).
        float pvx = 0.0f, pvy = 0.0f;
        predictProjectileVelocity(cache, 201u, 10, 0.0f, 0.27f, pvx, pvy);
        predictProjectileVelocity(cache, 201u, 11, 0.0f, 0.05f, pvx, pvy);
        CHECK(fabsf(pvy - (0.05f + g)) < 1e-5f);
        CHECK(predictProjectileThreatensCircle(0.0f, 17.55f, pvx, pvy, hitR, bubX, bubY, bubR));
        CHECK(!predictProjectileThreatensCircle(0.0f, 17.55f, 0.0f, 0.05f, hitR, bubX, bubY, bubR));

        // Vertical Turnip apex (vx == 0, vy == 0 after prevVy == +0.14): still predicts -0.14 drop.
        predictProjectileVelocity(cache, 202u, 20, 0.0f, 0.14f, pvx, pvy);
        predictProjectileVelocity(cache, 202u, 21, 0.0f, 0.0f, pvx, pvy);
        CHECK(fabsf(pvy + 0.14f) < 1e-5f);
    }

    // 3c. Decelerating Boomerang returning before shield bubble: linear overshoots
    // and shields prematurely (normal shield / whiff), parabolic avoids false trigger!
    {
        resetProjectileMotionCache(cache);
        float pvx = 0.0f, pvy = 0.0f;
        // Boomerang decelerating right at -0.25/frame: vx = 0.45 -> 0.20, true next vx = -0.05.
        predictProjectileVelocity(cache, 203u, 30, 0.45f, 0.0f, pvx, pvy);
        predictProjectileVelocity(cache, 203u, 31, 0.20f, 0.0f, pvx, pvy);
        CHECK(fabsf(pvx - (-0.05f)) < 1e-5f);
        // Bubble left edge at x = 0.10 (bubX = 10.10, bubR = 8.0, hitR = 2.0 -> touch at 0.10).
        // Current x = 0.0: linear x + 0.20 = 0.20 crosses 0.10 (premature!),
        // while true parabolic x - 0.05 = -0.05 turns back without touching!
        CHECK(predictProjectileThreatensCircle(0.0f, 8.0f, 0.20f, 0.0f, 2.0f, 10.10f, 8.0f, 8.0f));
        CHECK(!predictProjectileThreatensCircle(0.0f, 8.0f, pvx, pvy, 2.0f, 10.10f, 8.0f, 8.0f));
    }

    // 3d. Mario Fireball / Doc Pill floor bounce: discontinuous velocity jump
    // (-1.8 -> +1.6, |dvy| = 3.4 > 0.65) MUST be rejected on the bounce frame,
    // then immediately resume exact gravity tracking on the next frame!
    {
        resetProjectileMotionCache(cache);
        float pvx = 0.0f, pvy = 0.0f;
        predictProjectileVelocity(cache, 204u, 40, 2.0f, -1.66f, pvx, pvy);
        predictProjectileVelocity(cache, 204u, 41, 2.0f, -1.80f, pvx, pvy);
        CHECK(fabsf(pvy - (-1.94f)) < 1e-5f);
        // Frame 42: bounces off stage floor -> vy jumps to +1.60!
        predictProjectileVelocity(cache, 204u, 42, 2.0f, 1.60f, pvx, pvy);
        CHECK(fabsf(pvy - 1.60f) < 1e-5f); // no +5.0 skyrocket
        // Frame 43: smooth gravity resumes -> vy = +1.46 -> predicts +1.32!
        predictProjectileVelocity(cache, 204u, 43, 2.0f, 1.46f, pvx, pvy);
        CHECK(fabsf(pvy - 1.32f) < 1e-5f);
    }

    // 3e. Idempotency (same frame queried twice by multi-part or 2 CPUs),
    // frame rollback (savestate load), and LRU eviction past kProjectileCacheSize.
    {
        resetProjectileMotionCache(cache);
        float vx1 = 0.0f, vy1 = 0.0f, vx2 = 0.0f, vy2 = 0.0f;
        predictProjectileVelocity(cache, 300u, 50, 1.0f, -0.50f, vx1, vy1);
        predictProjectileVelocity(cache, 300u, 51, 1.0f, -0.65f, vx1, vy1);
        predictProjectileVelocity(cache, 300u, 51, 1.0f, -0.65f, vx2, vy2);
        CHECK(fabsf(vy1 - (-0.80f)) < 1e-5f);
        CHECK(fabsf(vy2 - vy1) < 1e-6f);

        // Savestate rollback (frame 51 -> frame 10) clears stale delta cleanly.
        predictProjectileVelocity(cache, 300u, 10, 1.0f, -0.20f, vx1, vy1);
        CHECK(fabsf(vy1 - (-0.20f)) < 1e-5f);

        // Overflow past 16 concurrent taskIds evicts cleanly with zero OOB.
        for (u32 id = 0; id < 24u; id++)
        {
            predictProjectileVelocity(cache, id, static_cast<s32>(10 + id), 1.5f, -0.1f, vx1, vy1);
            CHECK(fabsf(vx1 - 1.5f) < 1e-5f);
        }
    }
}

// ---- 4. Full 45-fighter recovery & Counter Action roster coverage -----------

TEST(cpu_ai_hardening, full_45_fighter_roster_recovery_and_counter_action_audit)
{
    const int n45 = static_cast<int>(sizeof(kAll45FighterKinds) / sizeof(kAll45FighterKinds[0]));
    CHECK_EQ(45, n45);

    // Every playable fighter 0x00..0x31 (including 0x1B Diddy Kong & 0x10 Nana)
    // has a valid recovery spec and actively steers back from BOTH sides.
    for (int i = 0; i < n45; i++)
    {
        int kind = kAll45FighterKinds[i];
        const FighterRecoverySpec& spec = recoverySpec(kind);
        CHECK_EQ(1, static_cast<int>(spec.valid));
        CHECK(spec.family < kFamCount);
        CHECK(spec.upBX > 0 || spec.sideBX > 0);

        for (int side = 0; side < 2; side++)
        {
            float startX = side == 0 ? 105.0f : -105.0f;
            for (int hasJump = 0; hasJump < 2; hasJump++)
            {
                RecoveryState st;
                recoveryStateReset(st);
                u32 rng = 0x5150u + static_cast<u32>(kind) * 73u + static_cast<u32>(side * 19 + hasJump * 7);
                RecoveryInput in = makeRecoveryIn(kind, startX, -28.0f, hasJump != 0);
                RecoveryOutput out;
                stepRecovery(in, st, rng, out);
                CHECK(out.active);
                if (side == 0)
                {
                    CHECK(out.stickX <= 0.01f || (out.buttons & (kRecBtnSpecial | kRecBtnJump)) != 0);
                }
                else
                {
                    CHECK(out.stickX >= -0.01f || (out.buttons & (kRecBtnSpecial | kRecBtnJump)) != 0);
                }
            }
        }
    }

    // All 5 unused Brawl slots + negative / out-of-range kinds return safe fallback.
    for (u32 i = 0; i < sizeof(kUnusedBrawlKinds) / sizeof(kUnusedBrawlKinds[0]); i++)
    {
        const FighterRecoverySpec& fb = recoverySpec(kUnusedBrawlKinds[i]);
        CHECK_EQ(1, static_cast<int>(fb.valid));
        CHECK_EQ(static_cast<int>(kFamArc), static_cast<int>(fb.family));
    }
    CHECK_EQ(static_cast<int>(kFamArc), static_cast<int>(recoverySpec(-1).family));
    CHECK_EQ(static_cast<int>(kFamArc), static_cast<int>(recoverySpec(kFtKindMax).family));
    CHECK_EQ(static_cast<int>(kFamArc), static_cast<int>(recoverySpec(0xFF).family));

    // Counter Action script validity & fitsKind gating across all 45 fighters
    // and all 3 lists (Ground, Air, Shield), plus out-of-range kinds.
    for (int list = 0; list < kListCount; list++)
    {
        int count = actionCount(list);
        CHECK(count > 10 && count <= 64);

        u8 defaults[8];
        poolDefaults(list, defaults);
        poolSanitize(list, defaults);

        for (int i = 0; i < n45; i++)
        {
            int kind = kAll45FighterKinds[i];
            int validScripts = 0;
            for (int idx = 1; idx < count; idx++)
            {
                int ak = actionKind(list, idx);
                const Action* act = actionFor(list, idx, kind);
                if (ak == kActionScript)
                {
                    const Action* base = action(list, idx);
                    REQUIRE(base != NULL);
                    bool expectFit = true;
                    if ((base->flags & kForDjc) != 0)
                    {
                        expectFit = (kind == 0x0A || kind == 0x1A || kind == 0x26);
                    }
                    else if ((base->flags & kForFloat) != 0)
                    {
                        expectFit = (kind == 0x0C || kind == 0x14 || kind == 0x26);
                    }
                    CHECK_EQ(expectFit, act != NULL);
                    if (act != NULL)
                    {
                        REQUIRE(act->steps != NULL);
                        int len = 0;
                        while (len < 64 && act->steps[len].frames != 0)
                        {
                            len++;
                        }
                        CHECK(len > 0 && len < 64);
                        validScripts++;
                    }
                }
                else if (ak == kActionPlaySlot)
                {
                    REQUIRE(act != NULL);
                    CHECK(act->playSlot >= 1 && act->playSlot <= record::kSlotCount);
                }
                else
                {
                    CHECK(act == NULL);
                }
            }
            CHECK(validScripts >= 15);
            int poolPick = randomPoolAction(list, defaults, kind, static_cast<u32>(kind + list));
            CHECK(poolPick > 0 && poolPick < count);
            CHECK(actionFor(list, poolPick, kind) != NULL);
        }

        // Out-of-bounds indices and unknown fighter kinds stay safe.
        CHECK_EQ(static_cast<int>(kActionNone), actionKind(list, -1));
        CHECK_EQ(static_cast<int>(kActionNone), actionKind(list, count));
        CHECK(actionFor(list, -1, 0x00) == NULL);
        CHECK(actionFor(list, count, 0x00) == NULL);
        CHECK(actionFor(list, 1, 0x7F) != NULL);
    }
}

// ---- 5. Verified P+ 3.2.1b recovery archetype bugfix regressions ------------

TEST(cpu_ai_hardening, verified_pplus_recovery_archetype_bugfixes)
{
    RecoveryState st;
    RecoveryOutput out;
    u32 rng = 0xC0DEu;

    // 5a. Pikachu (0x07): 0x117 is Quick Attack Up-B (NOT Side-B Skull Bash!).
    // Must aim 360-degrees with distinct angles for zip 1 (0x1DB) and zip 2 (0x1DC)
    // and must NOT hold kRecBtnSpecial!
    recoveryStateReset(st);
    RecoveryInput pika = makeRecoveryIn(0x07, 108.0f, -28.0f, false);
    pika.status = 0x117;
    pika.recoveryMixup = 3; // Direct
    pika.subaction = 0x1DB;
    pika.animFrame = 4.0f;
    stepRecovery(pika, st, rng, out);
    CHECK(out.active);
    CHECK_EQ(0u, out.buttons & kRecBtnSpecial);
    CHECK(out.stickY > 0.35f);
    float px1 = out.stickX, py1 = out.stickY;

    pika.subaction = 0x1DC;
    stepRecovery(pika, st, rng, out);
    CHECK_EQ(0u, out.buttons & kRecBtnSpecial);
    CHECK(px1 * out.stickX + py1 * out.stickY < 0.85f);

    // Pikachu Skull Bash charge (0x119, 0x11A) holds Special far offstage,
    // while launch (0x11B) releases Special, and SpecialAirHiEnd (0x118) drifts inward.
    recoveryStateReset(st);
    RecoveryInput pikaSb = makeRecoveryIn(0x07, 120.0f, 0.0f, false);
    pikaSb.status = 0x119;
    pikaSb.animFrame = 6.0f;
    stepRecovery(pikaSb, st, rng, out);
    CHECK_EQ(static_cast<u32>(kRecBtnSpecial), out.buttons & kRecBtnSpecial);

    pikaSb.status = 0x11B;
    stepRecovery(pikaSb, st, rng, out);
    CHECK_EQ(0u, out.buttons & kRecBtnSpecial);

    pikaSb.status = 0x118;
    pikaSb.x = 60.0f;
    pikaSb.y = 20.0f;
    stepRecovery(pikaSb, st, rng, out);
    CHECK(out.stickX < -0.5f);

    // 5b. Sheik (0x0E): status 0x11D with subaction 0x1DF (SpecialAirHiEnd)
    // drifts cleanly inward without re-aiming.
    recoveryStateReset(st);
    RecoveryInput sheikEnd = makeRecoveryIn(0x0E, 88.0f, 5.0f, false);
    sheikEnd.status = 0x11D;
    sheikEnd.subaction = 0x1DF;
    stepRecovery(sheikEnd, st, rng, out);
    CHECK(out.active);
    CHECK(out.stickX < -0.5f);
    CHECK(fabsf(out.stickY) < 0.01f);

    // 5c. Zero Suit Samus (0x18): Flip Jump continuation (0x11D) steers toward stage.
    recoveryStateReset(st);
    RecoveryInput zssFlip = makeRecoveryIn(0x18, 105.0f, -15.0f, false);
    zssFlip.status = 0x11D;
    zssFlip.canAct = false;
    stepRecovery(zssFlip, st, rng, out);
    CHECK(out.active);
    CHECK(out.stickX < -0.5f);

    // 5d. Lucas (0x1A): PKT2 endlag (0x11E) drifts toward stage center (and outward under ceiling).
    recoveryStateReset(st);
    RecoveryInput lucasEnd = makeRecoveryIn(0x1A, 92.0f, 20.0f, false);
    lucasEnd.status = 0x11E;
    stepRecovery(lucasEnd, st, rng, out);
    CHECK(out.active);
    CHECK(out.stickX < -0.5f);

    lucasEnd.ceilingAbove = true;
    stepRecovery(lucasEnd, st, rng, out);
    CHECK(out.stickX > 0.5f);

    // 5e. R.O.B. (0x23): Robo Burner flight (0x118) pulses kRecBtnSpecial below ledge.
    recoveryStateReset(st);
    RecoveryInput rob = makeRecoveryIn(0x23, 110.0f, -35.0f, false);
    rob.status = 0x118;
    bool robBoosted = false;
    for (int f = 0; f < 4; f++)
    {
        stepRecovery(rob, st, rng, out);
        CHECK(out.active);
        CHECK(out.stickX < -0.5f);
        if ((out.buttons & kRecBtnSpecial) != 0)
        {
            robBoosted = true;
        }
        rob.lastButtons = out.buttons;
    }
    CHECK(robBoosted);

    // 5f. Knuckles (0x2D): Wall climb (0x117 / 0x11C) climbs UP below ledge and
    // jumps off onto stage near/above ledge; 0x123 Up-B steers toward stage.
    recoveryStateReset(st);
    RecoveryInput knuxWall = makeRecoveryIn(0x2D, 70.0f, -20.0f, false);
    knuxWall.status = 0x117;
    stepRecovery(knuxWall, st, rng, out);
    CHECK(out.active);
    CHECK(out.stickY > 0.9f);
    CHECK(out.stickX < -0.5f);
    CHECK_EQ(0u, out.buttons);

    knuxWall.status = 0x11C;
    knuxWall.y = -2.0f; // within 4u of ledge -> jump off toward stage
    stepRecovery(knuxWall, st, rng, out);
    CHECK((out.buttons & kRecBtnJump) != 0);

    knuxWall.status = 0x123;
    knuxWall.x = 100.0f;
    knuxWall.y = -25.0f;
    stepRecovery(knuxWall, st, rng, out);
    CHECK(out.stickX < -0.5f);

    // 5g. Sonic (0x2F): Spring Up-B (0x123) steers toward stage.
    recoveryStateReset(st);
    RecoveryInput sonic = makeRecoveryIn(0x2F, 102.0f, -20.0f, false);
    sonic.status = 0x123;
    stepRecovery(sonic, st, rng, out);
    CHECK(out.active);
    CHECK(out.stickX < -0.5f);

    // 5h. Lucario (0x21): 1 full P+ Aura Charge (laFloat == 60.0f) enables
    // Aura Cancel options (kOptUpBCancel / kOptDownBCancel); 59.0f does not.
    bool sawCancelAt60 = false;
    bool sawCancelAt59 = false;
    for (u32 trial = 0; trial < 64; trial++)
    {
        recoveryStateReset(st);
        u32 trng = 0xD100u + trial * 53u;
        RecoveryInput luc60 = makeRecoveryIn(0x21, 105.0f, -25.0f, false);
        luc60.laFloat = 60.0f;
        stepRecovery(luc60, st, trng, out);
        if (st.option == kOptUpBCancel || st.option == kOptDownBCancel)
        {
            sawCancelAt60 = true;
        }

        recoveryStateReset(st);
        RecoveryInput luc59 = luc60;
        luc59.laFloat = 59.0f;
        stepRecovery(luc59, st, trng, out);
        if (st.option == kOptUpBCancel || st.option == kOptDownBCancel)
        {
            sawCancelAt59 = true;
        }
    }
    CHECK(sawCancelAt60);
    CHECK(!sawCancelAt59);
}

TEST(cpu_ai_hardening, infinite_shield_until_hit_persists_until_guard_release)
{
    bool hit = false;

    // Off never refills.
    CHECK(!stepCpuShield(kShieldsOff, game::kStatusGuard, hit));
    CHECK(!stepCpuShield(kShieldsOff, game::kStatusGuardDamage, hit));
    CHECK(hit);

    // Until Hit: refills before hit, stops on Guard_Damage, stays stopped across
    // return to Guard (e.g. kAfter -> enterIdle while holding shield), and only
    // resumes refilling once guard is actually released (!inGuard).
    hit = false;
    CHECK(stepCpuShield(kShieldsUntilHit, game::kStatusWait, hit));
    CHECK(stepCpuShield(kShieldsUntilHit, game::kStatusGuardOn, hit));
    CHECK(stepCpuShield(kShieldsUntilHit, game::kStatusGuard, hit));
    CHECK(!hit);
    CHECK(!stepCpuShield(kShieldsUntilHit, game::kStatusGuardDamage, hit));
    CHECK(hit);
    // Shieldstun ends back to Guard while still holding shield: MUST NOT refill!
    CHECK(!stepCpuShield(kShieldsUntilHit, game::kStatusGuard, hit));
    CHECK(!stepCpuShield(kShieldsUntilHit, game::kStatusGuard, hit));
    // Re-entering Guard_Damage keeps hit latched.
    CHECK(!stepCpuShield(kShieldsUntilHit, game::kStatusGuardDamage, hit));
    CHECK(!stepCpuShield(kShieldsUntilHit, game::kStatusGuard, hit));
    // Dropping guard (Guard_Off / JumpSquat / Wait) clears hit and restores fresh shield refill.
    CHECK(stepCpuShield(kShieldsUntilHit, game::kStatusGuardOff, hit));
    CHECK(!hit);
    CHECK(stepCpuShield(kShieldsUntilHit, game::kStatusGuardOn, hit));
    CHECK(stepCpuShield(kShieldsUntilHit, game::kStatusGuard, hit));

    // guardHit flag latches even on a 0-shieldstun reentry while in Guard.
    CHECK(!stepCpuShield(kShieldsUntilHit, game::kStatusGuard, hit, true));
    CHECK(hit);
    CHECK(!stepCpuShield(kShieldsUntilHit, game::kStatusGuard, hit, false));

    // Always On always refills even after Guard_Damage.
    CHECK(stepCpuShield(kShieldsOn, game::kStatusGuardDamage, hit));
    CHECK(stepCpuShield(kShieldsOn, game::kStatusGuard, hit));
}

TEST(cpu_ai_hardening, nana_throw_override_works_under_kWithNana_lab_and_recording)
{
    Frame zero = {0u, 0.0f, 0.0f};
    Frame aiUp = {0u, 0.0f, 1.0f};
    Frame recBack = {0u, -1.0f, 0.0f};
    Frame out = zero;
    bool outStill = false;

    // 1. CPU ICs under CPU AI: Lab (mirrorNana = true, mirrored = neutral, Nana AI throws Up):
    //    nanaThrow = Forward overrides to +lr and clears holdStickStill.
    CHECK(resolveNanaSubFrame(true, main::kNanaThrowForward, true, zero, true,
                              game::kStatusCatchWait, 1.0f, aiUp, out, outStill));
    CHECK_NEAR(1.0f, out.x, 1e-4f);
    CHECK_NEAR(0.0f, out.y, 1e-4f);
    CHECK_EQ(0u, out.buttons);
    CHECK(!outStill);

    // 2. CPU ICs under Recording (mirrorNana = true, mirrored frame has throw stick, AI neutral):
    //    nanaThrow = Down overrides mirrored frame cleanly.
    CHECK(resolveNanaSubFrame(true, main::kNanaThrowDown, true, recBack, true,
                              game::kStatusCatchWait, -1.0f, zero, out, outStill));
    CHECK_NEAR(0.0f, out.x, 1e-4f);
    CHECK_NEAR(-1.0f, out.y, 1e-4f);
    CHECK(!outStill);

    // 3. Outside Catch_Wait, mirrored frame & still flag pass through untouched.
    CHECK(resolveNanaSubFrame(true, main::kNanaThrowForward, true, recBack, true,
                              game::kStatusWait, 1.0f, aiUp, out, outStill));
    CHECK_NEAR(-1.0f, out.x, 1e-4f);
    CHECK(outStill);

    // 4. Non-mirrored (Vanilla / Human ICs) with no trigger returns false (do not overwrite input).
    CHECK(!resolveNanaSubFrame(true, main::kNanaThrowBack, false, zero, false,
                               game::kStatusCatchWait, 1.0f, zero, out, outStill));
    // Non-mirrored with Nana AI trigger overrides cleanly.
    CHECK(resolveNanaSubFrame(true, main::kNanaThrowBack, false, zero, false,
                              game::kStatusCatchWait, 1.0f, aiUp, out, outStill));
    CHECK_NEAR(-1.0f, out.x, 1e-4f);
    CHECK_NEAR(0.0f, out.y, 1e-4f);
}

TEST(cpu_ai_hardening, proximity_preempt_yields_to_active_brain_and_multirev_playback_counter)
{
    // Curated bit 1 always preempts regardless of Brain state.
    CHECK(cpuCanPreemptForExtra(1u, false, true, true, 2, kCueRunning, true, true));

    // Proximity trigger bit 128 runs ONLY when Brain is cleanly idle with no active
    // counter/delay/script/pending/recording/cue/hold/recovery work.
    CHECK(cpuCanPreemptForExtra(128u, true, false, false, -1, kCueNone, false, false));
    CHECK(!cpuCanPreemptForExtra(128u, false, false, false, -1, kCueNone, false, false)); // kHit/kCounter/kAfter/etc.
    CHECK(!cpuCanPreemptForExtra(128u, true, true, false, -1, kCueNone, false, false));   // active script
    CHECK(!cpuCanPreemptForExtra(128u, true, false, true, -1, kCueNone, false, false));   // pending retry
    CHECK(!cpuCanPreemptForExtra(128u, true, false, false, 0, kCueNone, false, false));   // Play Slot N recording
    CHECK(!cpuCanPreemptForExtra(128u, true, false, false, -1, kCueWaiting, false, false));
    CHECK(!cpuCanPreemptForExtra(128u, true, false, false, -1, kCueNone, true, false));   // held input
    CHECK(!cpuCanPreemptForExtra(128u, true, false, false, -1, kCueNone, false, true));   // recovering
    CHECK(!cpuCanPreemptForExtra(0u, true, false, false, -1, kCueNone, false, false));    // neither bit set

    // Recording > CPU Counter: On CPU Hit must ignore Advanced Counter Disable when Multi-Reversal != 0.
    CHECK(cpuPlaybackHitCounterDisabled(0u, 1, kLogicDisable));
    CHECK(!cpuPlaybackHitCounterDisabled(0u, 1, kLogicCustom));
    CHECK(!cpuPlaybackHitCounterDisabled(0u, 0, kLogicDisable));
    CHECK(!cpuPlaybackHitCounterDisabled(0u, kAdvancedHits + 1, kLogicDisable));
    CHECK(!cpuPlaybackHitCounterDisabled(1u, 1, kLogicDisable)); // Multi-Reversal On -> never disabled!
    CHECK(!cpuPlaybackHitCounterDisabled(2u, 2, kLogicDisable));
}

TEST(cpu_ai_hardening, shield_counter_bail_retains_guard_and_combo_escape_ownership)
{
    // Non-shield counters never emit holdShield on early bail.
    CHECK(!cpuCounterBailHoldShield(false, kBehaviorShield, true));
    CHECK(!cpuCounterBailHoldShield(false, kBehaviorShield, false));

    // Waiting for !takeable on an OoS counter keeps guard held for every behavior so
    // the shield does not drop into 15f Guard_Off before the counter can start.
    for (u8 b = kBehaviorStand; b <= kBehaviorPerfectShield; b++)
    {
        CHECK(cpuCounterBailHoldShield(true, b, true));
    }

    // Terminal counter exits (!counterChoice / NULL action / empty Play Slot) keep guard
    // held ONLY when Behavior is Shield; other behaviors release shield cleanly.
    CHECK(cpuCounterBailHoldShield(true, kBehaviorShield, false));
    CHECK(!cpuCounterBailHoldShield(true, kBehaviorStand, false));
    CHECK(!cpuCounterBailHoldShield(true, kBehaviorCrouch, false));
    CHECK(!cpuCounterBailHoldShield(true, kBehaviorJump, false));
    CHECK(!cpuCounterBailHoldShield(true, kBehaviorPerfectShield, false));

    // Combo Lab owns post-hitstun escape (including None) whenever comboEnabled && !recoveryTrainer
    // && !shieldKind && !useCpuCounters, regardless of Auto-Reset (fixPosition).
    CHECK(cpuComboEscapeActive(false, 1u, 0u, false));
    CHECK(!cpuComboEscapeActive(true, 1u, 0u, false));  // shield hit uses Shield Counter
    CHECK(!cpuComboEscapeActive(false, 0u, 0u, false)); // General Lab uses CPU Options
    CHECK(!cpuComboEscapeActive(false, 1u, 1u, false)); // Edgeguard recovery trainer uses CPU Options
    CHECK(!cpuComboEscapeActive(false, 1u, 0u, true));  // Combo Escape: Counter delegates to CPU Options
}
