// Adversarial PSA bytecode fuzzer (frame_data.cpp, psa_opcodes.cpp,
// psa_inspector_core.h) and shrinking stateful invariant fuzzer covering all
// 15 pure drill & challenge cores plus the drill HUD state machine.
#define TM_MODULE_EXTRA 1

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "extra/frame_data.h"

// Include frame_data.cpp directly with renamed external symbols so file-local
// script walkers (`build`, `walk`, `scan`, `ticksUntil`, `query`) can be
// hammered directly without duplicate linkage against test_frame_data.cpp.
#define frameDataAttach fuzz_fd_attach
#define frameDataDetach fuzz_fd_detach
#define frameDataReset fuzz_fd_reset
#define frameDataFrame fuzz_fd_frame
#define frameDataActIn fuzz_fd_actIn
#define framesUntilActionable fuzz_fd_framesUntilActionable
#define frameDataShieldHoldFullMove fuzz_fd_shieldHoldFullMove
#define frameRecord fuzz_fd_frameRecord
#define frameDataFramesUntil fuzz_fd_framesUntil
#define frameDataMeasured fuzz_fd_measured
#define frameDataLastShieldPrediction fuzz_fd_lastShieldPrediction
#define g_fdTrace fuzz_fd_trace
#include "extra/frame_data.cpp"
#undef g_fdTrace
#undef frameDataLastShieldPrediction
#undef frameDataMeasured
#undef frameDataFramesUntil
#undef frameRecord
#undef frameDataShieldHoldFullMove
#undef framesUntilActionable
#undef frameDataActIn
#undef frameDataFrame
#undef frameDataReset
#undef frameDataDetach
#undef frameDataAttach

#include "extra/challenge_cancel_sprint_core.h"
#include "extra/challenge_flow_course_core.h"
#include "extra/challenge_reaction_techchase_core.h"
#include "extra/challenge_recovery_floorhug_core.h"
#include "extra/challenge_snake_recovery_core.h"
#include "extra/drill_breverse_core.h"
#include "extra/drill_dacus_core.h"
#include "extra/drill_float_djc_core.h"
#include "extra/drill_floorhug_core.h"
#include "extra/drill_footstool_agt_core.h"
#include "extra/drill_hud_core.h"
#include "extra/drill_lcancel_core.h"
#include "extra/drill_ledge_core.h"
#include "extra/drill_powershield_core.h"
#include "extra/drill_rar_core.h"
#include "extra/drill_wavedash_core.h"
#include "extra/psa_inspector_core.h"
#include "extra/psa_opcodes.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/game/status_ids.h"

namespace {
    using namespace tm;
    using host::prop::isFiniteFloat;
    using host::prop::makeInf;
    using host::prop::makeNaN;
    using host::prop::Rng;

    enum { kMaxShrinkSteps = 160 };

    // Delta-debugging trace minimizer for stateful drill/challenge inputs.
    template <typename EventT, typename PredT>
    int shrinkDrillSeq(EventT* seq, int len, PredT& fails)
    {
        if (len <= 1 || len > kMaxShrinkSteps || !fails(seq, len))
        {
            return len;
        }
        EventT scratch[kMaxShrinkSteps];
        int curLen = len;
        int chunk = curLen / 2;
        while (chunk >= 1 && curLen > 1)
        {
            bool removed = false;
            for (int pos = 0; pos < curLen;)
            {
                int end = pos + chunk;
                if (end > curLen)
                {
                    end = curLen;
                }
                int candLen = curLen - (end - pos);
                if (candLen <= 0)
                {
                    break;
                }
                if (pos > 0)
                {
                    memcpy(scratch, seq, sizeof(EventT) * static_cast<size_t>(pos));
                }
                if (end < curLen)
                {
                    memcpy(scratch + pos, seq + end, sizeof(EventT) * static_cast<size_t>(curLen - end));
                }
                if (fails(scratch, candLen))
                {
                    memcpy(seq, scratch, sizeof(EventT) * static_cast<size_t>(candLen));
                    curLen = candLen;
                    removed = true;
                }
                else
                {
                    pos += chunk;
                }
            }
            if (!removed)
            {
                chunk /= 2;
            }
            else if (chunk > curLen / 2)
            {
                chunk = curLen / 2;
            }
        }
        return curLen;
    }

    template <typename EventT, typename PredT>
    bool verifyWithShrink(const char* coreName, u32 seed, EventT* trace, int len, PredT& pred)
    {
        if (pred(trace, len))
        {
            int shrunk = shrinkDrillSeq(trace, len, pred);
            pred(trace, shrunk);
            host::test::fail(__FILE__, __LINE__,
                             "%s fuzz failed seed=0x%08x (len %d -> shrunk %d, step %u): %s",
                             coreName, seed, len, shrunk, pred.failStep, pred.reason);
            return false;
        }
        return true;
    }

    static s16 pickDrillStatus(Rng& rng)
    {
        static const s16 kSt[] = {
            game::kStatusWait,       game::kStatusWalk,        game::kStatusWalkBrake,
            game::kStatusDash,       game::kStatusRun,         game::kStatusRunBrake,
            game::kStatusTurn,       game::kStatusTurnDash,    game::kStatusTurnRun,
            game::kStatusJumpSquat,  game::kStatusJump,        game::kStatusJumpAerial,
            game::kStatusFly,        game::kStatusFall,        game::kStatusFallAerial,
            game::kStatusFallSpecial, game::kStatusSquat,      game::kStatusSquatWait,
            game::kStatusLanding,    game::kStatusLandingLight, game::kStatusLandingAttackAir,
            game::kStatusLandingFallSpecial, game::kStatusGuardOn, game::kStatusGuard,
            game::kStatusGuardOff,   game::kStatusGuardDamage, game::kStatusEscape,
            game::kStatusEscapeF,    game::kStatusEscapeB,     game::kStatusEscapeAir,
            game::kStatusAttack,     game::kStatusAttackDash,  game::kStatusAttackHi4Start,
            game::kStatusAttackHi4Hold, game::kStatusAttackHi4, game::kStatusAttackAir,
            game::kStatusCatch,      game::kStatusCatchDash,   game::kStatusCatchPull,
            game::kStatusCatchDashPull, game::kStatusThrow,    game::kStatusCapturePulled,
            game::kStatusDamage,     game::kStatusDamageAir,   game::kStatusDamageFly,
            game::kStatusDamageFlyRoll, game::kStatusDamageFall, game::kStatusDown,
            game::kStatusDownDamage, game::kStatusDownStand,   game::kStatusDownStandAttack,
            game::kStatusPassive,    game::kStatusPassiveFb,   game::kStatusTreadJump,
            game::kStatusTreadDamage, game::kStatusTreadDamageRv, game::kStatusTreadDamageAir,
            game::kStatusTreadFall,  game::kStatusCliffCatchMove, game::kStatusCliffCatch,
            game::kStatusCliffWait,  game::kStatusCliffAttack, game::kStatusCliffEscape,
            game::kStatusCliffJump1, game::kStatusCliffJump2,  game::kStatusAirLasso,
            game::kStatusAirLassoFailure, game::kStatusItemThrow, game::kStatusDead,
            game::kStatusRebirth,    game::kStatusStandby,     game::kStatusAppeal,
            game::kStatusSpecialN,   game::kStatusSpecialS,    game::kStatusSpecialHi,
            game::kStatusSpecialLw,  0x117, 0x118, 0x119, 0x11A, 0x11B, 0x11C, 0x11D, 0x11E,
            0x11F, 0x120, 0x121, 0x12D
        };
        if (rng.coin(90u))
        {
            return kSt[rng.next() % (sizeof(kSt) / sizeof(kSt[0]))];
        }
        return static_cast<s16>(rng.intRange(-2, 0x140));
    }

    static float pickCoordFloat(Rng& rng)
    {
        if (rng.coin(25u))
        {
            static const float kC[] = {0.0f, -0.0f, 1e-5f, -1e-5f, 0.7f, -0.7f, 1.0f, -1.0f, 3.0f, -3.0f,
                                       50.0f, -50.0f, 1000.0f, -1000.0f, 10000.0f, -10000.0f};
            return kC[rng.next() % (sizeof(kC) / sizeof(kC[0]))];
        }
        return rng.floatRange(-180.0f, 180.0f);
    }

    static float pickStickFloat(Rng& rng)
    {
        if (rng.coin(25u))
        {
            static const float kS[] = {0.0f, -0.0f, 0.28f, -0.28f, 0.7f, -0.7f, 0.73f, -0.73f, 1.0f, -1.0f};
            return kS[rng.next() % (sizeof(kS) / sizeof(kS[0]))];
        }
        return rng.floatRange(-1.0f, 1.0f);
    }

    static extra::StageGeometry makeBfStage()
    {
        extra::StageGeometry g;
        memset(&g, 0, sizeof(g));
        g.blast.left = -224.0f;
        g.blast.right = 224.0f;
        g.blast.top = 200.0f;
        g.blast.bottom = -108.0f;
        g.blast.valid = true;
        g.floor.leftX = -68.4f;
        g.floor.rightX = 68.4f;
        g.floor.leftY = 0.0f;
        g.floor.rightY = 0.0f;
        g.floor.centerY = 0.0f;
        g.floor.valid = true;
        g.hasLedges = true;
        g.leftLedge.x = -68.4f;
        g.leftLedge.y = 0.0f;
        g.leftLedge.dir = 1.0f;
        g.rightLedge.x = 68.4f;
        g.rightLedge.y = 0.0f;
        g.rightLedge.dir = -1.0f;
        g.platformCount = 3;
        g.platforms[0].leftX = -57.6f;
        g.platforms[0].rightX = -20.0f;
        g.platforms[0].y = 27.2f;
        g.platforms[0].valid = true;
        g.platforms[1].leftX = 20.0f;
        g.platforms[1].rightX = 57.6f;
        g.platforms[1].y = 27.2f;
        g.platforms[1].valid = true;
        g.platforms[2].leftX = -18.8f;
        g.platforms[2].rightX = 18.8f;
        g.platforms[2].y = 54.4f;
        g.platforms[2].valid = true;
        return g;
    }

    static extra::StageGeometry makeFdStage()
    {
        extra::StageGeometry g = makeBfStage();
        g.floor.leftX = -85.5f;
        g.floor.rightX = 85.5f;
        g.leftLedge.x = -85.5f;
        g.rightLedge.x = 85.5f;
        g.platformCount = 0;
        return g;
    }

    // ---- PSA Bytecode Arena Builder in Broadway-safe MEM2 ----

    struct PsaArena {
        static const u32 kCmdBase = 0x92100000u;
        static const u32 kArgBase = 0x92500000u;
        u32 cmdCursor;
        u32 argCursor;

        void reset()
        {
            cmdCursor = kCmdBase;
            argCursor = kArgBase;
        }

        u32 emitRaw(u32 head, u32 argPtr)
        {
            u32 at = cmdCursor;
            host::mem::setWord(at, head);
            host::mem::setWord(at + 4, argPtr);
            cmdCursor += 8;
            return at;
        }

        u32 emitArgs(u32 k0, u32 v0, int count = 1, u32 k1 = 0, u32 v1 = 0, u32 k2 = 0, u32 v2 = 0)
        {
            u32 at = argCursor;
            host::mem::setWord(at, k0);
            host::mem::setWord(at + 4, v0);
            if (count >= 2)
            {
                host::mem::setWord(at + 8, k1);
                host::mem::setWord(at + 12, v1);
            }
            if (count >= 3)
            {
                host::mem::setWord(at + 16, k2);
                host::mem::setWord(at + 20, v2);
            }
            argCursor += static_cast<u32>(count) * 8u;
            return at;
        }
    };

    static u32 pickHostilePtr(Rng& rng, u32 scriptStart, u32 scriptEnd)
    {
        static const u32 kBadPtrs[] = {
            0x00000000u, 0x00000004u, 0x00000001u, 0x7FFFFFFCu, 0x7FFFFFFFu,
            0x817FFFFCu, 0x81800000u, 0x8FFFFFFCu, 0x935FFFFCu, 0x93600000u,
            0x93600004u, 0xDEADBEEFu, 0xFFFFFFFFu
        };
        u32 roll = rng.u32Range(0u, 99u);
        if (roll < 35u && scriptEnd > scriptStart)
        {
            u32 cmds = (scriptEnd - scriptStart) / 8u;
            return scriptStart + (rng.next() % cmds) * 8u;
        }
        if (roll < 55u)
        {
            return scriptStart + static_cast<u32>(rng.u32Range(1u, 3u));
        }
        return kBadPtrs[rng.next() % (sizeof(kBadPtrs) / sizeof(kBadPtrs[0]))];
    }

    static u32 generateAdversarialScript(PsaArena& arena, Rng& rng, int maxCmds)
    {
        u32 start = arena.cmdCursor;
        int n = rng.intRange(1, maxCmds);
        u32 estEnd = start + static_cast<u32>(n) * 8u;

        for (int i = 0; i < n; i++)
        {
            u32 roll = rng.u32Range(0u, 99u);
            if (roll < 8u)
            {
                static const s32 kWaits[] = {0, -1, -60000, 1, 60000, 300000, 0x7FFFFFFF, static_cast<s32>(0x80000000u)};
                u32 argPtr = arena.emitArgs(rng.coin(80u) ? 1u : rng.u32Range(0u, 7u),
                                            static_cast<u32>(kWaits[rng.next() % 8u]));
                u32 type = rng.coin(50u) ? 0x01u : 0x02u;
                arena.emitRaw((type << 16) | (1u << 8), argPtr);
            }
            else if (roll < 18u)
            {
                if (rng.coin(60u))
                {
                    static const s32 kLoopCnts[] = {0x7FFFFFFF, -1, static_cast<s32>(0x80000000u), 0, 1, 2, 5, 1000};
                    u32 argPtr = arena.emitArgs(0u, static_cast<u32>(kLoopCnts[rng.next() % 8u]));
                    arena.emitRaw((0x04u << 16) | (1u << 8), argPtr);
                }
                else
                {
                    arena.emitRaw((0x05u << 16), 0u);
                }
            }
            else if (roll < 30u)
            {
                u32 target = pickHostilePtr(rng, start, estEnd);
                u32 argPtr = arena.emitArgs(rng.coin(85u) ? 2u : 0u, target);
                u32 type = rng.coin(50u) ? 0x07u : 0x09u;
                arena.emitRaw((type << 16) | (1u << 8), argPtr);
            }
            else if (roll < 52u)
            {
                static const u32 kCtrl[] = {0x0Au, 0x0Bu, 0x0Cu, 0x0Du, 0x0Eu, 0x0Fu, 0x10u, 0x11u, 0x12u, 0x13u,
                                            0x14u, 0x15u, 0x16u, 0x17u, 0x18u, 0x03u, 0x06u, 0x08u};
                u32 type = kCtrl[rng.next() % (sizeof(kCtrl) / sizeof(kCtrl[0]))];
                u32 argPtr = arena.emitArgs(6u, rng.next() & 0xFu);
                arena.emitRaw((type << 16) | (1u << 8), argPtr);
            }
            else if (roll < 64u)
            {
                static const s32 kRates[] = {0, -1, -60000, -600000, 1, 60000, 120000, 0x7FFFFFFF,
                                             static_cast<s32>(0x80000000u)};
                u32 kind = rng.coin(75u) ? 1u : 5u;
                u32 argc = rng.coin(50u) ? 1u : 2u;
                u32 argPtr = arena.emitArgs(kind, static_cast<u32>(kRates[rng.next() % 9u]), static_cast<int>(argc), 0u,
                                            0u);
                arena.emitRaw((0x04u << 24) | (0x07u << 16) | (argc << 8), argPtr);
            }
            else if (roll < 78u)
            {
                u32 sub = rng.u32Range(0u, 6u);
                if (sub == 0u)
                {
                    arena.emitRaw((0x64u << 24) | (rng.u32Range(0u, 3u) << 16), 0u);
                }
                else if (sub == 1u)
                {
                    u32 argPtr = arena.emitArgs(0u, static_cast<u32>(rng.intRange(-4, 40)));
                    arena.emitRaw((0x02u << 24) | (0x0Au << 16) | (1u << 8), argPtr);
                }
                else if (sub == 2u)
                {
                    u32 argPtr = arena.emitArgs(0u, rng.u32Range(0u, 40u));
                    static const u32 kColl[] = {0x00u, 0x03u, 0x04u, 0x05u, 0x08u, 0x0Au, 0x0Du, 0x0Fu, 0x15u, 0x2Bu};
                    u32 ct = kColl[rng.next() % (sizeof(kColl) / sizeof(kColl[0]))];
                    arena.emitRaw((0x06u << 24) | (ct << 16) | (1u << 8), argPtr);
                }
                else if (sub == 3u)
                {
                    u32 argPtr = arena.emitArgs(0u, 0u, 3, 0u, static_cast<u32>(rng.intRange(-2, 0x200)), 6u,
                                                rng.u32Range(0u, 8u));
                    arena.emitRaw((0x02u << 24) | (0x00u << 16) | (3u << 8), argPtr);
                }
                else if (sub == 4u)
                {
                    u32 argPtr = arena.emitArgs(6u, rng.u32Range(0u, 8u));
                    arena.emitRaw((0x02u << 24) | (0x04u << 16) | (1u << 8), argPtr);
                }
                else if (sub == 5u)
                {
                    u32 argPtr = arena.emitArgs(1u, 600000u);
                    arena.emitRaw((0x04u << 24) | (0x06u << 16) | (1u << 8), argPtr);
                }
                else
                {
                    u32 argPtr = arena.emitArgs(0u, 0x44u);
                    arena.emitRaw((0x04u << 24) | (0x00u << 16) | (1u << 8), argPtr);
                }
            }
            else
            {
                u32 head = rng.next();
                u32 badArg = rng.coin(50u) ? 0u : pickHostilePtr(rng, arena.argCursor, arena.argCursor);
                arena.emitRaw(head, badArg);
            }
        }

        if (rng.coin(50u))
        {
            arena.emitRaw(0u, 0u);
        }
        return start;
    }

    static void checkFrameRecordInvariants(const extra::FrameRecord& rec)
    {
        CHECK((rec.flags & extra::kFdValid) != 0);
        CHECK(rec.hitCount <= extra::kFdMaxHit);
        CHECK(rec.bodyCount <= extra::kFdMaxBody);
        CHECK(rec.rateCount <= extra::kFdMaxRate);
        CHECK(rec.commands <= extra::kFdMaxActCommands + extra::kFdMaxSubCommands + 128);
        CHECK(rec.end[0] <= extra::kFdEndOther);
        CHECK(rec.end[1] <= extra::kFdEndOther);
    }

    // ---- Shrinking stateful invariant predicates for all 15 drill/challenge cores ----

    struct LcPred {
        u32 failStep;
        char reason[160];
        extra::LcCoreState finalSt;

        bool operator()(const extra::LcFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::lcCoreResetAll(finalSt);
            for (int i = 0; i < len; i++)
            {
                if ((i % 37) == 36)
                {
                    extra::LcCoreState before = finalSt;
                    extra::lcCoreResetTransient(finalSt);
                    if (before.seq != finalSt.seq
                        || memcmp(&before.stats, &finalSt.stats, sizeof(extra::LcStats)) != 0)
                    {
                        snprintf(reason, sizeof(reason), "lcCoreResetTransient altered stats/seq");
                        failStep = static_cast<u32>(i);
                        return true;
                    }
                }
                bool isNew = false;
                extra::lcCoreStep(finalSt, seq[i], &isNew);
                if (finalSt.last.outcome > extra::kLcMissNoPress || finalSt.last.context > extra::kLcContextShield
                    || finalSt.last.inputKind > extra::kLcInputZPress)
                {
                    snprintf(reason, sizeof(reason), "enum OOB out=%u ctx=%u kind=%u",
                             static_cast<unsigned>(finalSt.last.outcome), static_cast<unsigned>(finalSt.last.context),
                             static_cast<unsigned>(finalSt.last.inputKind));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (finalSt.last.outcome == extra::kLcSuccessManual
                    && (finalSt.last.pressFrame < 1 || finalSt.last.pressFrame > extra::kLcCoreWindowFrames))
                {
                    snprintf(reason, sizeof(reason), "manual pressFrame=%d OOB",
                             static_cast<int>(finalSt.last.pressFrame));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                const extra::LcStats& st = finalSt.stats;
                if (st.successes + st.autoSuccesses > st.total
                    || st.whiffTotal + st.hitTotal + st.shieldTotal != st.total
                    || st.whiffHits > st.whiffTotal || st.hitHits > st.hitTotal || st.shieldHits > st.shieldTotal
                    || st.streak > st.bestStreak || st.bestStreak > st.successes)
                {
                    snprintf(reason, sizeof(reason), "stats inconsistency tot=%u suc=%u str=%u/%u", st.total,
                             st.successes, st.streak, st.bestStreak);
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct WdPred {
        u32 failStep;
        char reason[160];
        extra::WdCoreState finalSt;

        bool operator()(const extra::WdFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::wdCoreResetAll(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::WdLandEvent land;
                extra::wdCoreStep(finalSt, seq[i], &land);
                const extra::WdStats& st = finalSt.stats;
                if (finalSt.phase > extra::kWdPhaseMissedLandWait || finalSt.last.kind > extra::kWdKindWaveland
                    || finalSt.last.outcome > extra::kWdMissZairTether)
                {
                    snprintf(reason, sizeof(reason), "enum OOB phase=%u kind=%u out=%u",
                             static_cast<unsigned>(finalSt.phase), static_cast<unsigned>(finalSt.last.kind),
                             static_cast<unsigned>(finalSt.last.outcome));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (st.wdPerfect > st.wdSuccesses || st.wdSuccesses > st.wdAttempts || st.wdStreak > st.wdBestStreak
                    || st.wdBestStreak > st.wdSuccesses || st.wlPerfect > st.wlSuccesses
                    || st.wlSuccesses > st.wlAttempts || st.wlStreak > st.wlBestStreak
                    || st.wlBestStreak > st.wlSuccesses)
                {
                    snprintf(reason, sizeof(reason), "wd/wl stats invariant broken");
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (!isFiniteFloat(finalSt.last.angleDeg) || finalSt.last.angleDeg < 0.0f
                    || !isFiniteFloat(finalSt.last.signedAngleDeg) || !isFiniteFloat(finalSt.last.expectedSpeed)
                    || finalSt.last.expectedSpeed < 0.0f || finalSt.last.expectedSpeed > extra::kWdMaxSpeed + 0.001f
                    || !isFiniteFloat(finalSt.last.slideDistance) || finalSt.last.slideDistance < 0.0f
                    || !isFiniteFloat(finalSt.last.signedSlideDx))
                {
                    snprintf(reason, sizeof(reason), "non-finite or negative float in WdResult");
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct LedgePred {
        u32 failStep;
        char reason[160];
        extra::LedgeCoreState finalSt;

        bool operator()(const extra::LedgeFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::ledgeCoreResetAll(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::LedgeFrameEvents evOut;
                extra::ledgeCoreStep(finalSt, seq[i], &evOut);
                if (finalSt.phase > extra::kLedgePhaseAirborne || finalSt.cellCount > extra::kLedgeCoreMaxCells
                    || finalSt.last.cellCount > extra::kLedgeCoreMaxCells
                    || finalSt.last.outcome > extra::kLedgeOutcomeLandedNoDodge
                    || finalSt.last.galint < -9999 || finalSt.last.galint > 9999)
                {
                    snprintf(reason, sizeof(reason), "ledge bounds phase=%u cells=%u galint=%d",
                             static_cast<unsigned>(finalSt.phase), static_cast<unsigned>(finalSt.cellCount),
                             static_cast<int>(finalSt.last.galint));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                for (int c = 0; c < static_cast<int>(finalSt.cellCount); c++)
                {
                    if (finalSt.cells[c] > extra::kLedgeCellGalint)
                    {
                        snprintf(reason, sizeof(reason), "cell[%d]=%u OOB", c, static_cast<unsigned>(finalSt.cells[c]));
                        failStep = static_cast<u32>(i);
                        return true;
                    }
                }
                const extra::LedgeStats& st = finalSt.stats;
                if (st.successes > st.attempts || st.tourneyWinners > st.attempts || st.sds > st.attempts
                    || st.streak > st.bestStreak || st.bestStreak > st.successes
                    || !isFiniteFloat(finalSt.last.airdodgeAngle) || finalSt.last.airdodgeAngle < 0.0f)
                {
                    snprintf(reason, sizeof(reason), "ledge stats/angle invariant broken");
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct RarPred {
        u32 failStep;
        char reason[160];
        extra::RarState finalSt;

        bool operator()(const extra::RarFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::rarReset(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::rarStep(finalSt, seq[i]);
                if (finalSt.phase > extra::kRarPhaseWalkTurnSquat || finalSt.last.outcome > extra::kRarFailWalkTurn
                    || finalSt.successBairCount + finalSt.successJumpOnlyCount > finalSt.attempts
                    || !isFiniteFloat(finalSt.last.momentumRetained) || finalSt.last.momentumRetained < 0.0f
                    || !isFiniteFloat(finalSt.last.takeoffVx) || !isFiniteFloat(finalSt.last.runVxPreTurn))
                {
                    snprintf(reason, sizeof(reason), "rar invariant broken phase=%u out=%u",
                             static_cast<unsigned>(finalSt.phase), static_cast<unsigned>(finalSt.last.outcome));
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct BRevPred {
        u32 failStep;
        char reason[160];
        extra::BReverseState finalSt;

        bool operator()(const extra::BReverseFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::breverseReset(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::breverseStep(finalSt, seq[i]);
                if (finalSt.phase > extra::kBRevPhaseLateWatch || finalSt.last.outcome > extra::kBRevNeutral
                    || finalSt.bReverseCount + finalSt.wavebounceCount + finalSt.turnaroundCount > finalSt.attempts
                    || finalSt.last.earlyFlickFrames > 3 || finalSt.last.lateFlickFrames > extra::kBRevLateWatchMax
                    || finalSt.lateWatchRemaining > extra::kBRevLateWatchMax
                    || !isFiniteFloat(finalSt.last.momentumRatio) || finalSt.last.momentumRatio < 0.0f
                    || !isFiniteFloat(finalSt.last.vxBefore) || !isFiniteFloat(finalSt.last.vxAfter))
                {
                    snprintf(reason, sizeof(reason), "breverse invariant broken phase=%u out=%u",
                             static_cast<unsigned>(finalSt.phase), static_cast<unsigned>(finalSt.last.outcome));
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct DacusPred {
        u32 failStep;
        char reason[160];
        extra::DacusState finalSt;

        bool operator()(const extra::DacusFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::dacusReset(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::dacusStep(finalSt, seq[i]);
                if (finalSt.last.outcome > extra::kDacusMissJumpCancel || finalSt.gatlingCount > finalSt.successCount
                    || finalSt.successCount > finalSt.attempts || !isFiniteFloat(finalSt.last.vxCarry)
                    || !isFiniteFloat(finalSt.last.slideDistance) || finalSt.last.slideDistance < 0.0f)
                {
                    snprintf(reason, sizeof(reason), "dacus invariant broken out=%u",
                             static_cast<unsigned>(finalSt.last.outcome));
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct PsPred {
        u32 failStep;
        char reason[160];
        extra::PsSlot finalSt;

        bool operator()(const extra::PsInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::psResetAll(finalSt);
            for (int i = 0; i < len; i++)
            {
                if ((i % 41) == 40)
                {
                    extra::PsSlot before = finalSt;
                    extra::psResetTransient(finalSt);
                    if (memcmp(&before.stats, &finalSt.stats, sizeof(extra::PsStats)) != 0
                        || memcmp(&before.last, &finalSt.last, sizeof(extra::PsResult)) != 0)
                    {
                        snprintf(reason, sizeof(reason), "psResetTransient altered stats/last");
                        failStep = static_cast<u32>(i);
                        return true;
                    }
                }
                extra::stepPowershield(seq[i], finalSt);
                const extra::PsStats& st = finalSt.stats;
                u32 sumAtt = st.physicalHits + st.reflectHits + st.earlyMisses + st.lateMisses + st.bufferedMisses;
                u32 hits = st.physicalHits + st.reflectHits;
                if (finalSt.psDropPhase > extra::kPsDropInGuardOff || finalSt.last.outcome > extra::kPsMissLate
                    || st.attempts != sumAtt || st.rePsHits > hits || st.lightToHardHits > hits
                    || st.streak > st.bestStreak || st.bestStreak > hits)
                {
                    snprintf(reason, sizeof(reason), "powershield invariant broken att=%u sum=%u", st.attempts, sumAtt);
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct FloatDjcPred {
        u32 failStep;
        char reason[160];
        extra::FloatDjcSlot finalSt;

        bool operator()(const extra::FloatDjcInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::floatDjcResetAll(finalSt);
            for (int i = 0; i < len; i++)
            {
                if ((i % 43) == 42)
                {
                    extra::FloatDjcSlot before = finalSt;
                    extra::floatDjcResetTransient(finalSt);
                    if (memcmp(&before.stats, &finalSt.stats, sizeof(extra::FloatDjcStats)) != 0
                        || memcmp(&before.last, &finalSt.last, sizeof(extra::FloatDjcResult)) != 0)
                    {
                        snprintf(reason, sizeof(reason), "floatDjcResetTransient altered stats/last");
                        failStep = static_cast<u32>(i);
                        return true;
                    }
                }
                extra::stepFloatDjc(seq[i], finalSt);
                const extra::FloatDjcStats& st = finalSt.stats;
                if (finalSt.last.fcOutcome > extra::kFcMissLCancel || finalSt.last.djcGrade > extra::kDjcLate
                    || finalSt.last.djcLandOutcome > extra::kDjcLandAirborneEnd
                    || st.fcSuccesses > st.fcAttempts || st.fcStreak > st.fcBestStreak
                    || st.fcBestStreak > st.fcSuccesses || st.djcInstant > st.djcAttempts
                    || st.djcStreak > st.djcBestStreak || st.djcBestStreak > st.djcInstant
                    || !isFiniteFloat(finalSt.last.fcEntryY) || !isFiniteFloat(finalSt.last.fcMinY)
                    || !isFiniteFloat(finalSt.last.djcVyBefore) || !isFiniteFloat(finalSt.last.djcVyAfter)
                    || !isFiniteFloat(finalSt.last.djcHeight))
                {
                    snprintf(reason, sizeof(reason), "float/djc invariant broken");
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct FloorhugPred {
        u32 failStep;
        char reason[160];
        extra::FloorhugState finalSt;

        bool operator()(const extra::FloorhugFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::floorhugReset(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::floorhugStep(finalSt, seq[i]);
                if (finalSt.phase > extra::kFhPhasePunishWatch || finalSt.last.outcome > extra::kFhMissedFloorhug
                    || finalSt.cancelCount > finalSt.hitCount || finalSt.last.hitstunSaved < 0
                    || finalSt.last.punishActFrame < 0 || !isFiniteFloat(finalSt.last.effectiveAsdiX)
                    || !isFiniteFloat(finalSt.last.effectiveAsdiY) || !isFiniteFloat(finalSt.last.landingFrame))
                {
                    snprintf(reason, sizeof(reason), "floorhug invariant broken phase=%u out=%u",
                             static_cast<unsigned>(finalSt.phase), static_cast<unsigned>(finalSt.last.outcome));
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct FootstoolPred {
        u32 failStep;
        char reason[160];
        extra::FootstoolAgtState finalSt;

        bool operator()(const extra::FootstoolAgtFrameInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::footstoolAgtReset(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::footstoolAgtStep(finalSt, seq[i]);
                if (finalSt.lastFootstool.outcome > extra::kFootstoolFailTauntLockout
                    || finalSt.lockCount > finalSt.footstoolCount || finalSt.currentAgtChain < 0
                    || !isFiniteFloat(finalSt.lastAgt.vxCarry) || !isFiniteFloat(finalSt.lastAgt.vyCarry))
                {
                    snprintf(reason, sizeof(reason), "footstool/agt invariant broken");
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct CancelSprintPred {
        u32 failStep;
        char reason[160];
        extra::CancelSprintState finalSt;

        bool operator()(const extra::ChallengeFrame* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::cancelSprintResetAll(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::cancelSprintStep(finalSt, seq[i]);
                u32 pct = extra::cancelSprintRatePct(finalSt);
                float avg = extra::cancelSprintAvgFrames(finalSt);
                if (finalSt.out.lastKind > extra::kCancelKindAsc || finalSt.out.perfectCount > finalSt.out.totalCancels
                    || finalSt.out.totalCancels > finalSt.out.attempts || finalSt.out.streak > finalSt.out.bestStreak
                    || finalSt.out.bestStreak > finalSt.out.totalCancels || pct > 100u || !isFiniteFloat(avg)
                    || avg < 0.0f)
                {
                    snprintf(reason, sizeof(reason), "cancel_sprint invariant broken pct=%u avg=%.3g", pct,
                             static_cast<double>(avg));
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct FlowStepEv {
        u8 geomMode; // 0=keep, 1=bf, 2=fd, 3=bad
        u8 snapToGate;
        extra::ChallengeFrame cf;
    };

    struct FlowPred {
        u32 failStep;
        char reason[160];
        extra::StageGeometry bf;
        extra::StageGeometry fd;
        extra::StageGeometry bad;
        extra::FlowCourseState finalSt;

        bool operator()(const FlowStepEv* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::flowCourseResetAll(finalSt);
            extra::flowCourseSetGeometry(finalSt, bf);
            for (int i = 0; i < len; i++)
            {
                if (seq[i].geomMode == 1)
                {
                    extra::flowCourseSetGeometry(finalSt, bf);
                }
                else if (seq[i].geomMode == 2)
                {
                    extra::flowCourseSetGeometry(finalSt, fd);
                }
                else if (seq[i].geomMode == 3)
                {
                    extra::flowCourseSetGeometry(finalSt, bad);
                }
                extra::ChallengeFrame cf = seq[i].cf;
                if (seq[i].snapToGate)
                {
                    cf.x = finalSt.out.gateX;
                    cf.y = finalSt.out.gateY;
                }
                extra::flowCourseStep(finalSt, cf);
                if (finalSt.out.activeGate >= extra::kFlowGateCount
                    || finalSt.out.flowStreak > finalSt.out.bestFlowStreak
                    || finalSt.out.bestFlowStreak > finalSt.out.coursesCompleted
                    || !isFiniteFloat(finalSt.out.gateX) || !isFiniteFloat(finalSt.out.gateY))
                {
                    snprintf(reason, sizeof(reason), "flow_course invariant broken gate=%u",
                             static_cast<unsigned>(finalSt.out.activeGate));
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct RtStepEv {
        extra::ChallengeFrame frames[2];
    };

    struct ReactionPred {
        u32 failStep;
        char reason[160];
        u16 cap;
        u16 ring[extra::kReactionRingCap];
        extra::ReactionTechchaseState finalSt;

        bool operator()(const RtStepEv* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            memset(ring, 0, sizeof(ring));
            extra::reactionTechchaseResetAll(finalSt, ring, cap);
            for (int i = 0; i < len; i++)
            {
                extra::reactionTechchaseStep(finalSt, seq[i].frames, 2, 0);
                if (finalSt.ringCap > extra::kReactionRingCap || finalSt.ringHead >= finalSt.ringCap
                    || finalSt.out.rlRingCount > finalSt.ringCap || finalSt.out.tcPhase > extra::kTcPhaseActionableWait
                    || finalSt.out.tcLastTool > extra::kTcToolAirdodge
                    || finalSt.out.tcPerfectEscapes > finalSt.out.tcEscapes
                    || finalSt.out.tcStreak > finalSt.out.tcBestStreak
                    || finalSt.out.tcBestStreak > finalSt.out.tcEscapes)
                {
                    snprintf(reason, sizeof(reason), "reaction_techchase bounds broken head=%u rc=%u",
                             static_cast<unsigned>(finalSt.ringHead), static_cast<unsigned>(finalSt.out.rlRingCount));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (finalSt.out.rlRingCount > 0u)
                {
                    if (!isFiniteFloat(finalSt.out.rlMeanFrames) || !isFiniteFloat(finalSt.out.rlMedianFrames)
                        || finalSt.out.rlMinFrames > finalSt.out.rlMaxFrames
                        || finalSt.out.rlMeanFrames < static_cast<float>(finalSt.out.rlMinFrames) - 0.01f
                        || finalSt.out.rlMeanFrames > static_cast<float>(finalSt.out.rlMaxFrames) + 0.01f
                        || finalSt.out.rlMedianFrames < static_cast<float>(finalSt.out.rlMinFrames) - 0.01f
                        || finalSt.out.rlMedianFrames > static_cast<float>(finalSt.out.rlMaxFrames) + 0.01f)
                    {
                        snprintf(reason, sizeof(reason), "reaction stats min/mean/med/max inconsistent");
                        failStep = static_cast<u32>(i);
                        return true;
                    }
                }
            }
            return false;
        }
    };

    struct RecFhStepEv {
        u8 geomPick;
        u8 fhOp; // 0=none, 1=hit, 2=hit+punish, 3=resetFh
        u8 fhOutcome;
        s16 fhSaved;
        extra::ChallengeFrame cf;
    };

    struct RecFhPred {
        u32 failStep;
        char reason[160];
        extra::StageGeometry bf;
        extra::StageGeometry fd;
        extra::StageGeometry bad;
        extra::RecoveryFloorhugState finalSt;

        bool operator()(const RecFhStepEv* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::recoveryFloorhugResetAll(finalSt);
            extra::FloorhugState fh;
            extra::floorhugReset(fh);
            for (int i = 0; i < len; i++)
            {
                const extra::StageGeometry& g = (seq[i].geomPick == 0) ? bf : ((seq[i].geomPick == 1) ? fd : bad);
                extra::recoverySweetspotStep(finalSt, g, seq[i].cf);
                if (seq[i].fhOp == 3)
                {
                    extra::floorhugReset(fh);
                }
                else if (seq[i].fhOp == 1 || seq[i].fhOp == 2)
                {
                    fh.hitCount++;
                    fh.last.outcome = seq[i].fhOutcome;
                    fh.last.hitstunSaved = seq[i].fhSaved;
                    if (seq[i].fhOp == 2)
                    {
                        fh.truePunishCount++;
                    }
                }
                extra::floorhugChallengeObserve(finalSt, fh);
                const extra::RecoveryFloorhugStats& o = finalSt.out;
                if (o.recLastGrade > extra::kRecGradeSd
                    || o.recAttempts != o.recSweetspots + o.recHighCount + o.recNoInvulnCount + o.recSdCount
                    || o.recStreak > o.recBestStreak || o.recBestStreak > o.recSweetspots
                    || o.fhSuccesses > o.fhReps || o.fhStreak > o.fhBestStreak || o.fhBestStreak > o.fhSuccesses
                    || !isFiniteFloat(o.recLastHeightDelta))
                {
                    snprintf(reason, sizeof(reason), "recovery_floorhug invariant broken");
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };

    struct SnakePred {
        u32 failStep;
        char reason[160];
        extra::StageGeometry bf;
        extra::StageGeometry bad;
        extra::SnakeRecoveryState finalSt;

        bool operator()(const extra::ChallengeFrame* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::snakeRecoveryResetAll(finalSt);
            for (int i = 0; i < len; i++)
            {
                extra::snakeRecoveryStep(finalSt, (i & 1) ? bf : bad, seq[i]);
                const extra::SnakeRecoveryStats& o = finalSt.out;
                if (o.cypherStacks > extra::kSnkMaxCypherStacks || o.lastSelfHitKind > extra::kSnakeSelfHitOther
                    || o.loopChain > o.bestLoopChain || o.bestLoopChain > o.refreshCount
                    || !isFiniteFloat(o.totalSelfDamage) || o.totalSelfDamage < 0.0f
                    || !isFiniteFloat(o.altitudeRecovered) || !isFiniteFloat(o.lastSelfHitDamage)
                    || o.lastSelfHitDamage < 0.0f)
                {
                    snprintf(reason, sizeof(reason), "snake_recovery invariant broken stacks=%u",
                             static_cast<unsigned>(o.cypherStacks));
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            return false;
        }
    };
}

TEST(fuzz_psa, adversarial_bytecode_walker_and_fsm_bounds)
{
    PsaArena arena;
    Rng rng(0x95A00001u);

    // 1. Deterministic crafted adversarial PSA structures:
    //    (a) Direct self-Goto & 2-node A <-> B cyclic Goto loop
    //    (b) Recursive self-Subroutine
    //    (c) SetLoop(0x7FFFFFFF), SetLoop(-1), SetLoop(0x80000000), SetLoop(0), 6-deep nested loops
    //    (d) 16-level deep If, 12-branch ElseIf, 12-case Switch/Default, mismatched If/EndSwitch
    //    (e) Chained FrameSpeedModifier (0, negative, INT_MAX, multiply x 6)
    //    (f) Null, unaligned (+1/+2/+3), and out-of-RAM pointers
    //    (g) Truncated command right at top of Broadway-safe MEM2 (0x935FFFF8)
    {
        arena.reset();
        extra::Live v;
        memset(&v, 0, sizeof(v));
        v.rate = 1.0f;
        v.status = game::kStatusAttack;
        extra::FrameRecord rec;

        // (a1) Direct self-Goto
        u32 selfGoto = arena.cmdCursor;
        arena.emitRaw((0x09u << 16) | (1u << 8), arena.emitArgs(2u, selfGoto));
        v.subStart = v.subCurrent = v.actStart = v.loopStart = reinterpret_cast<const u32*>(selfGoto);
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
        CHECK((rec.flags & extra::kFdLoop) != 0);

        // (a2) 2-node A <-> B cyclic Goto
        u32 nodeA = arena.cmdCursor;
        u32 nodeB = nodeA + 8u;
        arena.emitRaw((0x09u << 16) | (1u << 8), arena.emitArgs(2u, nodeB));
        arena.emitRaw((0x09u << 16) | (1u << 8), arena.emitArgs(2u, nodeA));
        v.subStart = v.subCurrent = reinterpret_cast<const u32*>(nodeA);
        v.actStart = v.subStart;
        v.loopStart = NULL;
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
        CHECK((rec.flags & extra::kFdLoop) != 0);

        // (b) Recursive self-Subroutine
        u32 selfCall = arena.cmdCursor;
        arena.emitRaw((0x07u << 16) | (1u << 8), arena.emitArgs(2u, selfCall));
        arena.emitRaw(0u, 0u);
        v.subStart = v.subCurrent = v.actStart = reinterpret_cast<const u32*>(selfCall);
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
        CHECK((rec.flags & extra::kFdCall) != 0);

        // (c) Extreme SetLoop counts & 6-deep nested loops (> kMaxLoops = 4)
        static const u32 kExtLoops[] = {0x7FFFFFFFu, 0xFFFFFFFFu, 0x80000000u, 0u};
        for (u32 li = 0; li < 4u; li++)
        {
            u32 lp = arena.cmdCursor;
            arena.emitRaw((0x04u << 16) | (1u << 8), arena.emitArgs(0u, kExtLoops[li]));
            arena.emitRaw((0x01u << 16) | (1u << 8), arena.emitArgs(1u, 60000u));
            arena.emitRaw((0x05u << 16), 0u);
            arena.emitRaw(0u, 0u);
            v.subStart = v.subCurrent = reinterpret_cast<const u32*>(lp);
            v.actStart = NULL;
            extra::build(rec, v);
            checkFrameRecordInvariants(rec);
            if (kExtLoops[li] != 0u)
            {
                CHECK((rec.flags & extra::kFdLoop) != 0);
            }
        }
        u32 deepLoop = arena.cmdCursor;
        for (int d = 0; d < 6; d++)
        {
            arena.emitRaw((0x04u << 16) | (1u << 8), arena.emitArgs(0u, 2u));
        }
        for (int d = 0; d < 6; d++)
        {
            arena.emitRaw((0x05u << 16), 0u);
        }
        arena.emitRaw(0u, 0u);
        v.subStart = v.subCurrent = reinterpret_cast<const u32*>(deepLoop);
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
        CHECK((rec.flags & extra::kFdLoop) != 0);

        // (d) 16-level deep If, 12-branch ElseIf, 12-case Switch/Default, mismatched If/EndSwitch
        u32 deepIf = arena.cmdCursor;
        for (int d = 0; d < 16; d++)
        {
            arena.emitRaw((0x0Au << 16) | (1u << 8), arena.emitArgs(6u, 7u));
        }
        arena.emitRaw((0x64u << 24), 0u);
        for (int d = 0; d < 16; d++)
        {
            arena.emitRaw((0x0Fu << 16), 0u);
        }
        arena.emitRaw(0u, 0u);
        v.subStart = v.subCurrent = v.actStart = reinterpret_cast<const u32*>(deepIf);
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);

        u32 wideIf = arena.cmdCursor;
        arena.emitRaw((0x0Au << 16) | (1u << 8), arena.emitArgs(6u, 7u));
        for (int b = 0; b < 20; b++)
        {
            arena.emitRaw((0x0Du << 16) | (1u << 8), arena.emitArgs(6u, 7u));
            arena.emitRaw((0x01u << 16) | (1u << 8), arena.emitArgs(1u, 60000u));
        }
        arena.emitRaw((0x0Fu << 16), 0u);
        arena.emitRaw(0u, 0u);
        v.subStart = v.subCurrent = v.actStart = reinterpret_cast<const u32*>(wideIf);
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
        CHECK((rec.flags & extra::kFdLoop) != 0);

        u32 wideSw = arena.cmdCursor;
        arena.emitRaw((0x10u << 16) | (1u << 8), arena.emitArgs(0u, 1u));
        for (int c = 0; c < 20; c++)
        {
            arena.emitRaw((0x11u << 16) | (1u << 8), arena.emitArgs(0u, static_cast<u32>(c)));
            arena.emitRaw((0x01u << 16) | (1u << 8), arena.emitArgs(1u, 60000u));
        }
        arena.emitRaw((0x12u << 16), 0u);
        arena.emitRaw((0x13u << 16), 0u);
        arena.emitRaw(0u, 0u);
        v.subStart = v.subCurrent = v.actStart = reinterpret_cast<const u32*>(wideSw);
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
        CHECK((rec.flags & extra::kFdLoop) != 0);

        // (e) Extreme FSM chain: 0, negative, INT_MAX, multiply x 6
        u32 fsmChain = arena.cmdCursor;
        for (int m = 0; m < 6; m++)
        {
            arena.emitRaw((0x01u << 16) | (1u << 8), arena.emitArgs(1u, 60000u));
            arena.emitRaw((0x04u << 24) | (0x07u << 16) | (2u << 8), arena.emitArgs(1u, 0x7FFFFFFFu, 2, 0u, 0u));
        }
        arena.emitRaw((0x64u << 24), 0u);
        arena.emitRaw(0u, 0u);
        v.subStart = v.subCurrent = reinterpret_cast<const u32*>(fsmChain);
        v.actStart = NULL;
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
        CHECK((rec.flags & extra::kFdOverflow) != 0);

        // (f) Null, unaligned, out-of-RAM start pointers
        static const u32 kBadStarts[] = {0u, 1u, 4u, 0x7FFFFFFCu, 0x81800000u, 0x92100001u, 0x92100002u,
                                         0x92100003u, 0x93600000u, 0xFFFFFFFFu};
        for (u32 i = 0; i < sizeof(kBadStarts) / sizeof(kBadStarts[0]); i++)
        {
            v.subStart = v.subCurrent = v.actStart = v.loopStart = reinterpret_cast<const u32*>(kBadStarts[i]);
            extra::build(rec, v);
            checkFrameRecordInvariants(rec);
        }

        // (g) Truncated command right at top of Broadway-safe MEM2 (0x935FFFF8)
        host::mem::setWord(0x935FFFF8u, (0x64u << 24));
        host::mem::setWord(0x935FFFFCu, 0u);
        v.subStart = v.subCurrent = reinterpret_cast<const u32*>(0x935FFFF8u);
        v.actStart = v.loopStart = NULL;
        extra::build(rec, v);
        checkFrameRecordInvariants(rec);
    }

    // 2. Randomized adversarial PSA script fuzzer: 600 seeds hammering subStart/actStart/loopStart + query + ticksUntil.
    host::fakes::FakeFighter& fakeF = host::fakes::addFighter();
    const int kSeeds = 600;
    for (int s = 0; s < kSeeds; s++)
    {
        arena.reset();
        u32 subAddr = generateAdversarialScript(arena, rng, 32);
        u32 actAddr = rng.coin(60u) ? generateAdversarialScript(arena, rng, 20) : 0u;
        u32 loopAddr = rng.coin(40u) ? generateAdversarialScript(arena, rng, 16) : 0u;

        extra::Live v;
        memset(&v, 0, sizeof(v));
        v.subStart = reinterpret_cast<const u32*>(subAddr);
        v.subCurrent = rng.coin(50u) ? v.subStart : reinterpret_cast<const u32*>(subAddr + 8u);
        v.actStart = actAddr != 0u ? reinterpret_cast<const u32*>(actAddr) : NULL;
        v.loopStart = loopAddr != 0u ? reinterpret_cast<const u32*>(loopAddr) : NULL;
        v.status = pickDrillStatus(rng);
        v.length = rng.intRange(-5, 120);
        v.hitlag = rng.intRange(0, 30);
        v.hitstun = rng.intRange(0, 40);
        v.shieldStun = rng.intRange(0, 20);
        v.air = rng.coin(50u);
        v.looped = rng.coin(20u);
        v.groups = rng.coin(25u) ? rng.next() : 0u;
        v.modules = fakeF.modules;

        static const float kFsmVals[] = {0.0f, -1.0f, -0.5f, 1e-6f, 0.25f, 1.0f, 1.875f, 100.0f, 1e20f, 0.0f, 0.0f, 0.0f};
        u32 rPick = rng.u32Range(0u, 11u);
        if (rPick == 9u)
        {
            v.rate = makeNaN();
        }
        else if (rPick == 10u)
        {
            v.rate = makeInf(false);
        }
        else if (rPick == 11u)
        {
            v.rate = makeInf(true);
        }
        else
        {
            v.rate = kFsmVals[rPick];
        }
        v.clock = rng.coin(15u) ? (rng.coin(50u) ? makeNaN() : makeInf(rng.coin(50u))) : rng.floatRange(-10.0f, 80.0f);
        v.frame = rng.coin(15u) ? makeNaN() : rng.floatRange(-5.0f, 100.0f);

        extra::Slot slot;
        memset(&slot, 0, sizeof(slot));
        slot.fighter = fakeF.fighter;
        extra::ActIn a = extra::query(slot, v);
        if ((slot.rec.flags & extra::kFdValid) != 0)
        {
            checkFrameRecordInvariants(slot.rec);
            bool byEnd = false;
            int ticks = extra::ticksUntil(slot.rec, v, slot.rec.openTime, true, byEnd);
            CHECK(ticks == -1 || (ticks >= 1 && ticks <= extra::kMaxTicks));
            (void)extra::frameDataMoreHits(slot.rec, v.clock, v.subCurrent != v.subStart, rng.coin(30u));
        }
        CHECK(a.how <= main::kActStun);
        CHECK(a.certain <= 1);
        CHECK(a.frames >= -1);

        if ((s % 25) == 0)
        {
            extra::Slot slot2;
            memset(&slot2, 0, sizeof(slot2));
            slot2.fighter = fakeF.fighter;
            extra::ActIn a2 = extra::query(slot2, v);
            CHECK_EQ(static_cast<int>(a.frames), static_cast<int>(a2.frames));
            CHECK_EQ(static_cast<int>(a.how), static_cast<int>(a2.how));
            CHECK_EQ(static_cast<int>(a.certain), static_cast<int>(a2.certain));
            CHECK_EQ(static_cast<int>(slot.rec.flags), static_cast<int>(slot2.rec.flags));
            CHECK_EQ(static_cast<int>(slot.rec.commands), static_cast<int>(slot2.rec.commands));
        }
    }

    NOTE("%d adversarial PSA scripts walked with zero hangs/OOB", kSeeds);
}

TEST(fuzz_psa, opcodes_and_inspector_formatting_canary_fuzz)
{
    extra::psaOpcodesAttach();
    Rng rng(0x95A00002u);

    for (int m = 0; m < 256; m++)
    {
        const char* p = extra::psaModulePrefix(static_cast<u8>(m));
        if (p != NULL)
        {
            CHECK(strlen(p) > 0 && strlen(p) < 16);
        }
    }

    static const int kCaps[] = {0, 1, 2, 3, 5, 8, 16, 48};
    for (int iter = 0; iter < 600; iter++)
    {
        u32 hdr = rng.next();
        if (iter < 10)
        {
            hdr = (iter == 0) ? 0u : ((iter == 1) ? 0x00020000u : 0xFFFFFFFFu);
        }
        extra::PsaCmdHeader dec = extra::psaDecodeCmdHeader(hdr);
        CHECK_EQ(static_cast<int>((hdr >> 24) & 0xFFu), static_cast<int>(dec.module));
        CHECK_EQ(static_cast<int>((hdr >> 16) & 0xFFu), static_cast<int>(dec.code));
        CHECK_EQ(static_cast<int>((hdr >> 8) & 0xFFu), static_cast<int>(dec.numArgs));

        int cap = kCaps[iter % (sizeof(kCaps) / sizeof(kCaps[0]))];
        char storage[64];
        memset(storage, 0xA5, sizeof(storage));
        extra::psaFormatOpcodeName(hdr, storage, cap);
        if (cap > 0)
        {
            CHECK(memchr(storage, '\0', static_cast<size_t>(cap)) != NULL);
        }
        for (int g = cap; g < 64; g++)
        {
            CHECK_EQ(0xA5, static_cast<unsigned char>(storage[g]));
        }

        static const u32 kEdgeArgs[] = {0u, 1u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu, 0x1000004Fu, 0x2200000Au,
                                        0xF5000001u};
        u32 argType = rng.coin(70u) ? rng.u32Range(0u, 6u) : rng.u32Range(7u, 255u);
        u32 argVal = rng.coin(50u) ? kEdgeArgs[rng.next() % 8u] : rng.next();
        memset(storage, 0xA5, sizeof(storage));
        extra::psaFormatArg(argType, argVal, storage, cap);
        if (cap > 0)
        {
            CHECK(memchr(storage, '\0', static_cast<size_t>(cap)) != NULL);
        }
        for (int g = cap; g < 64; g++)
        {
            CHECK_EQ(0xA5, static_cast<unsigned char>(storage[g]));
        }

        extra::PsaArgSnapshot args[extra::kPsaMaxArgs];
        for (int a = 0; a < extra::kPsaMaxArgs; a++)
        {
            args[a].type = rng.u32Range(0u, 9u);
            args[a].content = rng.next();
        }
        memset(storage, 0xA5, sizeof(storage));
        extra::psaFormatFocusCommand(hdr, rng.coin(20u) ? NULL : args, rng.u32Range(0u, 20u), storage, cap);
        if (cap > 0)
        {
            CHECK(memchr(storage, '\0', static_cast<size_t>(cap)) != NULL);
        }
        for (int g = cap; g < 64; g++)
        {
            CHECK_EQ(0xA5, static_cast<unsigned char>(storage[g]));
        }

        float sv = rng.coin(25u) ? (rng.coin(50u) ? makeNaN() : makeInf(rng.coin(50u))) : rng.floatRange(-1000.0f, 1000.0f);
        float lf = rng.coin(25u) ? (rng.coin(50u) ? makeNaN() : makeInf(rng.coin(50u))) : rng.floatRange(-1000.0f, 1000.0f);
        float clamped = extra::psaClampDisplay(sv, 0.0f, 99.99f);
        CHECK(isFiniteFloat(clamped) && clamped >= 0.0f && clamped <= 99.99f);

        float waitOut = -1.0f;
        u8 wk = extra::psaDecodeWait(rng.u32Range(0u, 15u), sv, lf, waitOut);
        CHECK(wk <= extra::kPsaWaitAsync);
        CHECK(waitOut == waitOut && waitOut >= 0.0f);

        if (cap >= 2)
        {
            memset(storage, 0xA5, sizeof(storage));
            extra::psaFormatWait(wk, waitOut, storage, cap);
            CHECK(memchr(storage, '\0', static_cast<size_t>(cap)) != NULL);
            CHECK(storage[cap] == static_cast<char>(0xA5));

            memset(storage, 0xA5, sizeof(storage));
            extra::psaFormatFsm(sv, storage, cap);
            CHECK(memchr(storage, '\0', static_cast<size_t>(cap)) != NULL);
            CHECK(storage[cap] == static_cast<char>(0xA5));

            memset(storage, 0xA5, sizeof(storage));
            extra::psaFormatSubHeader(rng.intRange(-10, 0x2000), rng.intRange(-10, 0x2000), sv,
                                      rng.coin(50u) ? -1 : rng.intRange(0, 50), lf, storage, cap);
            CHECK(memchr(storage, '\0', static_cast<size_t>(cap)) != NULL);
            CHECK(storage[cap] == static_cast<char>(0xA5));
        }
    }

    for (int iter = 0; iter < 150; iter++)
    {
        extra::PsaThreadSnapshot th[extra::kPsaThreadCount];
        memset(th, 0, sizeof(th));
        for (int i = 0; i < extra::kPsaThreadCount; i++)
        {
            th[i].id = static_cast<u32>(i);
            th[i].active = rng.coin(50u) ? 1 : 0;
            th[i].cmdHeader = rng.coin(60u) ? rng.next() : 0u;
        }
        int maxOut = rng.intRange(0, extra::kPsaDisplayRows);
        int picks[extra::kPsaDisplayRows];
        int n = extra::psaSelectDisplayThreads(th, picks, maxOut);
        CHECK(n >= 0 && n <= maxOut);
        for (int k = 0; k < n; k++)
        {
            CHECK(picks[k] >= 0 && picks[k] < extra::kPsaThreadCount);
            CHECK(th[picks[k]].active != 0);
        }
        int focus = extra::psaSelectFocusThread(th);
        CHECK(focus >= -1 && focus < extra::kPsaThreadCount);
        if (focus >= 0)
        {
            CHECK(th[focus].active != 0 && th[focus].cmdHeader != 0u);
        }
    }

    extra::psaOpcodesDetach();
    NOTE("256 modules, 600 canary formatting runs, 150 thread-select runs");
}

// ---- Shrinking stateful fuzzers for ALL 10 drill_*_core.h cores ----

TEST(fuzz_drills, movement_cores_lcancel_wavedash_ledge_rar)
{
    const int kSeeds = 25;
    const int kSteps = 128;
    int totalFrames = 0;

    // 1. drill_lcancel_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD1C00000u + static_cast<u32>(s) * 0x101u;
        Rng rng(seed);
        extra::LcFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusWait;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::LcFrameInput& in = trace[i];
            in.frame = f;
            in.prevStatus = prevSt;
            in.status = pickDrillStatus(rng);
            in.motionKind = static_cast<s16>(rng.intRange(-1, 0x70));
            in.hitlag = static_cast<s16>(rng.intRange(-2, 12));
            in.lCancelCounter = rng.intRange(-25, 10);
            in.analogLRState = rng.intRange(0, 3);
            in.digitalGuardEdge = rng.coin(35u) ? 1 : 0;
            in.digitalAttackEdge = rng.coin(35u) ? 1 : 0;
            in.attackActive = rng.coin(25u) ? 1 : 0;
            in.dealtHit = rng.coin(20u) ? 1 : 0;
            in.dealtShield = rng.coin(20u) ? 1 : 0;
            in.autoLCancelActive = rng.coin(20u) ? 1 : 0;
            in.inputBuffer3fActive = rng.coin(20u) ? 1 : 0;
            if (rng.coin(25u))
            {
                in.eventCount = 2;
                in.events[0].prev = prevSt;
                in.events[0].status = game::kStatusAttackAir;
                in.events[0].motionKind = 0x62;
                in.events[1].prev = game::kStatusAttackAir;
                in.events[1].status = rng.coin(75u) ? game::kStatusLandingAttackAir : game::kStatusLanding;
                in.events[1].lCancel = static_cast<s16>(rng.intRange(-15, 8));
                in.events[1].motionKind = 0x62;
                in.status = in.events[1].status;
            }
            else
            {
                in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
                int lim = in.eventCount < extra::kLcCoreMaxEvents ? static_cast<int>(in.eventCount)
                                                                  : extra::kLcCoreMaxEvents;
                s16 cur = prevSt;
                for (int k = 0; k < lim; k++)
                {
                    in.events[k].prev = cur;
                    in.events[k].status = pickDrillStatus(rng);
                    in.events[k].motionKind = static_cast<s16>(rng.intRange(-1, 0x70));
                    in.events[k].lCancel = static_cast<s16>(rng.intRange(-20, 10));
                    cur = in.events[k].status;
                }
            }
            prevSt = in.status;
        }
        LcPred pred;
        if (!verifyWithShrink("drill_lcancel", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::LcCoreState fresh;
        extra::lcCoreResetAll(fresh);
        extra::lcCoreResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::LcCoreState)));
    }

    // 2. drill_wavedash_core.h
    {
        static const s8 kRawStick[] = {-128, -100, -96, -28, -1, 0, 1, 28, 96, 100, 127};
        for (u32 a = 0; a < sizeof(kRawStick); a++)
        {
            for (u32 b = 0; b < sizeof(kRawStick); b++)
            {
                float sx = 0.0f, sy = 0.0f;
                extra::wdNormalizeRawStick(kRawStick[a], kRawStick[b], sx, sy);
                CHECK(isFiniteFloat(sx) && sx >= -1.0f && sx <= 1.0f);
                CHECK(isFiniteFloat(sy) && sy >= -1.0f && sy <= 1.0f);
                float spd = extra::wdAirdodgeSpeed(sx, sy);
                float ang = extra::wdStickAngleDeg(sx, sy);
                CHECK(isFiniteFloat(spd) && spd >= 0.0f && spd <= extra::kWdMaxSpeed + 0.001f);
                CHECK(isFiniteFloat(ang) && ang >= 0.0f && ang <= 90.001f);
            }
        }
    }
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD2D00000u + static_cast<u32>(s) * 0x103u;
        Rng rng(seed);
        extra::WdFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusWait;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::WdFrameInput& in = trace[i];
            in.frame = f;
            in.prevStatus = prevSt;
            in.status = pickDrillStatus(rng);
            in.hitstun = static_cast<s16>(rng.coin(80u) ? 0 : rng.intRange(1, 20));
            in.airborne = rng.coin(50u) ? 1 : 0;
            in.actionable = rng.coin(40u) ? 1 : 0;
            in.onPlatform = rng.coin(35u) ? 1 : 0;
            in.guardEdge = rng.coin(30u) ? 1 : 0;
            in.buttons = rng.next();
            in.x = pickCoordFloat(rng);
            in.y = pickCoordFloat(rng);
            in.stickX = pickStickFloat(rng);
            in.stickY = pickStickFloat(rng);

            if (rng.coin(25u))
            {
                in.eventCount = 4;
                in.events[0].prev = prevSt;
                in.events[0].status = game::kStatusJumpSquat;
                in.events[1].prev = game::kStatusJumpSquat;
                in.events[1].status = game::kStatusJump;
                in.events[1].flags = rng.coin(50u) ? extra::kWdCoreShortHopFlag : 0u;
                in.events[2].prev = game::kStatusJump;
                in.events[2].status = game::kStatusEscapeAir;
                in.events[3].prev = game::kStatusEscapeAir;
                in.events[3].status = rng.coin(75u) ? game::kStatusLandingFallSpecial : game::kStatusFall;
                in.status = in.events[3].status;
            }
            else
            {
                in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
                int lim = in.eventCount < extra::kWdCoreMaxEvents ? static_cast<int>(in.eventCount)
                                                                  : extra::kWdCoreMaxEvents;
                s16 cur = prevSt;
                for (int k = 0; k < lim; k++)
                {
                    in.events[k].prev = cur;
                    in.events[k].status = pickDrillStatus(rng);
                    in.events[k].flags = rng.next();
                    in.events[k].airborne = rng.coin(50u) ? 1 : 0;
                    cur = in.events[k].status;
                }
            }
            prevSt = in.status;
        }
        WdPred pred;
        if (!verifyWithShrink("drill_wavedash", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::WdCoreState fresh;
        extra::wdCoreResetAll(fresh);
        extra::wdCoreResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::WdCoreState)));
    }

    // 3. drill_ledge_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD3ED0000u + static_cast<u32>(s) * 0x107u;
        Rng rng(seed);
        extra::LedgeFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusWait;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::LedgeFrameInput& in = trace[i];
            in.frame = f;
            in.prevStatus = prevSt;
            in.status = pickDrillStatus(rng);
            in.motionKind = static_cast<s16>(rng.coin(20u) ? extra::kLedgeMotCliffJumpSlow1 : rng.intRange(-1, 0x100));
            in.hitstun = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 20));
            in.xluFrames = rng.intRange(-5, 35);
            in.ledgeGrabCount = static_cast<u8>(rng.u32Range(0u, 10u));
            in.airborne = rng.coin(50u) ? 1 : 0;
            in.actionable = rng.coin(40u) ? 1 : 0;
            in.neutralLatch = rng.coin(50u) ? 1 : 0;
            in.damage = rng.floatRange(0.0f, 300.0f);
            in.stickX = pickStickFloat(rng);
            in.stickY = pickStickFloat(rng);
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kLedgeCoreMaxEvents ? static_cast<int>(in.eventCount)
                                                                 : extra::kLedgeCoreMaxEvents;
            s16 cur = prevSt;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = cur;
                in.events[k].status = pickDrillStatus(rng);
                in.events[k].motionKind = in.motionKind;
                in.events[k].airborne = rng.coin(50u) ? 1 : 0;
                cur = in.events[k].status;
            }
            prevSt = in.status;
        }
        LedgePred pred;
        if (!verifyWithShrink("drill_ledge", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::LedgeCoreState fresh;
        extra::ledgeCoreResetAll(fresh);
        extra::ledgeCoreResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::LedgeCoreState)));
    }

    // 4. drill_rar_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD4A40000u + static_cast<u32>(s) * 0x109u;
        Rng rng(seed);
        extra::RarFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusRun;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::RarFrameInput& in = trace[i];
            in.frame = f;
            in.status = pickDrillStatus(rng);
            in.motionKind = rng.coin(35u) ? static_cast<s16>(extra::kRarMotionAttackAirB)
                                          : static_cast<s16>(rng.intRange(0x60, 0x6A));
            in.hitstun = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 20));
            in.airborne = rng.coin(50u) ? 1 : 0;
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.lr = rng.coin(50u) ? 1.0f : -1.0f;
            in.vx = pickCoordFloat(rng);
            if (rng.coin(25u))
            {
                in.eventCount = 4;
                in.events[0].prev = game::kStatusRun;
                in.events[0].status = game::kStatusTurnRun;
                in.events[1].prev = game::kStatusTurnRun;
                in.events[1].status = game::kStatusJumpSquat;
                in.events[2].prev = game::kStatusJumpSquat;
                in.events[2].status = game::kStatusJump;
                in.events[3].prev = game::kStatusJump;
                in.events[3].status = game::kStatusAttackAir;
                in.status = game::kStatusAttackAir;
                in.airborne = 1;
            }
            else
            {
                in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
                int lim = in.eventCount < extra::kRarMaxEvents ? static_cast<int>(in.eventCount) : extra::kRarMaxEvents;
                s16 cur = prevSt;
                for (int k = 0; k < lim; k++)
                {
                    in.events[k].prev = cur;
                    in.events[k].status = pickDrillStatus(rng);
                    cur = in.events[k].status;
                }
            }
            prevSt = in.status;
        }
        RarPred pred;
        if (!verifyWithShrink("drill_rar", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::RarState fresh;
        extra::rarReset(fresh);
        extra::rarReset(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::RarState)));
    }

    NOTE("%d frames across L-Cancel, Wavedash, Ledge, RAR cores", totalFrames);
}

TEST(fuzz_drills, tech_cores_breverse_dacus_powershield_float_djc)
{
    const int kSeeds = 25;
    const int kSteps = 128;
    int totalFrames = 0;

    // 5. drill_breverse_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD5B40000u + static_cast<u32>(s) * 0x10Du;
        Rng rng(seed);
        extra::BReverseFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusFall;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::BReverseFrameInput& in = trace[i];
            in.frame = f;
            in.status = rng.coin(45u) ? static_cast<s16>(game::kStatusSpecialN + rng.intRange(0, 3))
                                      : pickDrillStatus(rng);
            in.hitstun = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 20));
            in.airborne = rng.coin(60u) ? 1 : 0;
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.laBasic55 = rng.intRange(-2, 6);
            in.lr = rng.coin(50u) ? 1.0f : -1.0f;
            in.vx = pickCoordFloat(rng);
            in.stickX = pickStickFloat(rng);
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kBRevMaxEvents ? static_cast<int>(in.eventCount) : extra::kBRevMaxEvents;
            s16 cur = prevSt;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = cur;
                in.events[k].status = pickDrillStatus(rng);
                cur = in.events[k].status;
            }
            prevSt = in.status;
        }
        BRevPred pred;
        if (!verifyWithShrink("drill_breverse", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::BReverseState fresh;
        extra::breverseReset(fresh);
        extra::breverseReset(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::BReverseState)));
    }

    // 6. drill_dacus_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD6DA0000u + static_cast<u32>(s) * 0x111u;
        Rng rng(seed);
        extra::DacusFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusDash;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::DacusFrameInput& in = trace[i];
            in.frame = f;
            in.status = pickDrillStatus(rng);
            in.hitlag = static_cast<s16>(rng.intRange(0, 10));
            in.prevHitlag = static_cast<s16>(rng.intRange(0, 10));
            in.hitstun = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 20));
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.hasLiveRaBasic1 = rng.coin(50u) ? 1 : 0;
            in.raBasic1 = rng.intRange(-2, 12);
            in.x = pickCoordFloat(rng);
            in.vx = pickCoordFloat(rng);
            in.stickY = pickStickFloat(rng);
            in.cStickY = pickStickFloat(rng);
            in.buttons = rng.next();
            in.triggerButtons = rng.next();
            if (rng.coin(20u))
            {
                in.eventCount = 2;
                in.events[0].prev = prevSt;
                in.events[0].status = game::kStatusAttackDash;
                in.events[1].prev = game::kStatusAttackDash;
                in.events[1].status = game::kStatusAttackHi4Start;
                in.status = game::kStatusAttackHi4Start;
            }
            else
            {
                in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
                int lim = in.eventCount < extra::kDacusMaxEvents ? static_cast<int>(in.eventCount)
                                                                 : extra::kDacusMaxEvents;
                s16 cur = prevSt;
                for (int k = 0; k < lim; k++)
                {
                    in.events[k].prev = cur;
                    in.events[k].status = pickDrillStatus(rng);
                    cur = in.events[k].status;
                }
            }
            prevSt = in.status;
        }
        DacusPred pred;
        if (!verifyWithShrink("drill_dacus", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::DacusState fresh;
        extra::dacusReset(fresh);
        extra::dacusReset(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::DacusState)));
    }

    // 7. drill_powershield_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD7950000u + static_cast<u32>(s) * 0x115u;
        Rng rng(seed);
        extra::PsInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusWait;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::PsInput& in = trace[i];
            in.frame = f;
            in.status = pickDrillStatus(rng);
            in.curHitlag = static_cast<s16>(rng.intRange(0, 8));
            in.prevHitlag = static_cast<s16>(rng.intRange(0, 8));
            in.raBasic1 = rng.intRange(-2, 4);
            in.raBasic3 = rng.intRange(-2, 6);
            in.laBasic77 = rng.intRange(0, 2);
            in.laBit96 = rng.coin(40u) ? 1 : 0;
            in.raBit10 = rng.coin(20u) ? 1 : 0;
            in.guardButton = rng.coin(50u) ? 1 : 0;
            in.shieldReceived = rng.coin(30u) ? 1 : 0;
            if (rng.coin(25u))
            {
                in.eventCount = 2;
                in.events[0].prev = rng.coin(40u) ? game::kStatusGuardOff : game::kStatusWait;
                in.events[0].status = game::kStatusGuardOn;
                in.events[1].prev = game::kStatusGuardOn;
                in.events[1].status = game::kStatusGuardDamage;
                in.status = game::kStatusGuardDamage;
            }
            else
            {
                in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
                int lim = in.eventCount < extra::kPsMaxEvents ? static_cast<int>(in.eventCount) : extra::kPsMaxEvents;
                s16 cur = prevSt;
                for (int k = 0; k < lim; k++)
                {
                    in.events[k].prev = cur;
                    in.events[k].status = pickDrillStatus(rng);
                    cur = in.events[k].status;
                }
            }
            prevSt = in.status;
        }
        PsPred pred;
        if (!verifyWithShrink("drill_powershield", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::PsSlot fresh;
        extra::psResetAll(fresh);
        extra::psResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::PsSlot)));
    }

    // 8. drill_float_djc_core.h
    static const int kFdFighters[] = {extra::kDrillFtPeach, extra::kDrillFtMewtwo, extra::kDrillFtGanondorf,
                                      extra::kDrillFtYoshi, extra::kDrillFtNess,   extra::kDrillFtLucas, 0x06};
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD8FD0000u + static_cast<u32>(s) * 0x119u;
        Rng rng(seed);
        extra::FloatDjcInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        int curFt = kFdFighters[s % 7];
        s16 prevSt = game::kStatusFall;

        for (int i = 0; i < kSteps; i++)
        {
            if (rng.coin(5u))
            {
                curFt = kFdFighters[rng.next() % 7u];
            }
            f += 1;
            extra::FloatDjcInput& in = trace[i];
            in.frame = f;
            in.ftKind = curFt;
            in.status = pickDrillStatus(rng);
            in.motionKind = rng.coin(45u) ? static_cast<s16>(rng.intRange(extra::kFdMotionAttackAirN,
                                                                          extra::kFdMotionAttackAirLw))
                                          : static_cast<s16>(rng.intRange(-1, 0x100));
            in.hitlag = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 8));
            in.hitstun = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 16));
            in.airborne = rng.coin(55u) ? 1 : 0;
            in.actionable = rng.coin(40u) ? 1 : 0;
            in.hoverActive = rng.coin(40u) ? 1 : 0;
            in.floatUsed = rng.coin(40u) ? 1 : 0;
            in.djcBit = rng.coin(40u) ? 1 : 0;
            in.floatRem = rng.intRange(-5, 160);
            in.y = pickCoordFloat(rng);
            in.vy = pickCoordFloat(rng);
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kFdMaxEvents ? static_cast<int>(in.eventCount) : extra::kFdMaxEvents;
            s16 cur = prevSt;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = cur;
                in.events[k].status = pickDrillStatus(rng);
                in.events[k].motionKind = in.motionKind;
                in.events[k].lCancel = static_cast<s16>(rng.intRange(-5, 8));
                in.events[k].airborne = rng.coin(50u) ? 1 : 0;
                cur = in.events[k].status;
            }
            prevSt = in.status;
        }
        FloatDjcPred pred;
        if (!verifyWithShrink("drill_float_djc", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::FloatDjcSlot fresh;
        extra::floatDjcResetAll(fresh);
        extra::floatDjcResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::FloatDjcSlot)));
    }

    NOTE("%d frames across B-Reverse, DACUS, Powershield, Float/DJC cores", totalFrames);
}

TEST(fuzz_drills, defense_and_item_cores_floorhug_footstool_agt)
{
    const int kSeeds = 25;
    const int kSteps = 128;
    int totalFrames = 0;

    {
        Rng hrng(0xD9F40001u);
        for (int i = 0; i < 300; i++)
        {
            float cx = hrng.coin(10u) ? makeNaN() : pickStickFloat(hrng);
            float cy = hrng.coin(10u) ? makeNaN() : pickStickFloat(hrng);
            float sx = hrng.coin(10u) ? makeNaN() : pickStickFloat(hrng);
            float sy = hrng.coin(10u) ? makeNaN() : pickStickFloat(hrng);
            float lr = hrng.coin(50u) ? 1.0f : -1.0f;
            extra::AsdiEval ev = extra::fhEvalAsdi(cx, cy, sx, sy, lr);
            CHECK(ev.hasAsdi <= 1 && ev.fromCStick <= 1 && ev.asdiDown <= 1);
            if (ev.hasAsdi != 0)
            {
                CHECK(isFiniteFloat(ev.effX) && isFiniteFloat(ev.effY));
            }
            s16 hs = static_cast<s16>(hrng.intRange(-20, 120));
            float lf = hrng.floatRange(-10.0f, 40.0f);
            s16 saved = extra::fhComputeHitstunSaved(hs, lf);
            CHECK(saved >= 0);
            if (hs > 0)
            {
                CHECK(saved <= hs);
            }
        }
    }

    // 9. drill_floorhug_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xD9F41000u + static_cast<u32>(s) * 0x121u;
        Rng rng(seed);
        extra::FloorhugFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusSquatWait;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::FloorhugFrameInput& in = trace[i];
            in.frame = f;
            in.status = pickDrillStatus(rng);
            in.hitlag = static_cast<s16>(rng.intRange(0, 8));
            in.prevHitlag = static_cast<s16>(rng.intRange(0, 8));
            in.hitstun = static_cast<s16>(rng.intRange(0, 30));
            in.prevHitstun = static_cast<s16>(rng.intRange(0, 30));
            in.airborne = rng.coin(50u) ? 1 : 0;
            in.actionable = rng.coin(40u) ? 1 : 0;
            in.hitReceived = rng.coin(25u) ? 1 : 0;
            in.shieldReceived = rng.coin(15u) ? 1 : 0;
            in.hitDealt = rng.coin(20u) ? 1 : 0;
            in.hitDealtTarget = static_cast<s8>(rng.intRange(-1, 3));
            in.attackerSlot = static_cast<s8>(rng.intRange(-1, 3));
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.lr = rng.coin(50u) ? 1.0f : -1.0f;
            in.stickX = pickStickFloat(rng);
            in.stickY = pickStickFloat(rng);
            in.cStickX = pickStickFloat(rng);
            in.cStickY = pickStickFloat(rng);
            in.motionFrame = rng.floatRange(0.0f, 30.0f);
            in.motionRate = rng.floatRange(0.0f, 3.0f);
            in.landingFrame = rng.floatRange(1.0f, 15.0f);
            in.attackerCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int aLim = in.attackerCount < extra::kFhMaxAttackers ? static_cast<int>(in.attackerCount)
                                                                 : extra::kFhMaxAttackers;
            for (int a = 0; a < aLim; a++)
            {
                in.attackers[a].slot = static_cast<s8>(a);
                in.attackers[a].status = pickDrillStatus(rng);
                in.attackers[a].hitlag = static_cast<s16>(rng.intRange(0, 6));
                in.attackers[a].hitstun = static_cast<s16>(rng.intRange(0, 10));
                in.attackers[a].actionable = rng.coin(40u) ? 1 : 0;
                in.attackers[a].outOfPlay = rng.coin(10u) ? 1 : 0;
            }
            if (rng.coin(25u))
            {
                in.hitReceived = 1;
                in.shieldReceived = 0;
                in.eventCount = 2;
                in.events[0].prev = game::kStatusSquatWait;
                in.events[0].status = game::kStatusDamageAir;
                in.events[1].prev = game::kStatusDamageAir;
                in.events[1].status = game::kStatusLanding;
                in.status = game::kStatusLanding;
                in.hitlag = 0;
            }
            else
            {
                in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
                int lim = in.eventCount < extra::kFhMaxEvents ? static_cast<int>(in.eventCount) : extra::kFhMaxEvents;
                s16 cur = prevSt;
                for (int k = 0; k < lim; k++)
                {
                    in.events[k].prev = cur;
                    in.events[k].status = pickDrillStatus(rng);
                    cur = in.events[k].status;
                }
            }
            prevSt = in.status;
        }
        FloorhugPred pred;
        if (!verifyWithShrink("drill_floorhug", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::FloorhugState fresh;
        extra::floorhugReset(fresh);
        extra::floorhugReset(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::FloorhugState)));
    }

    // 10. drill_footstool_agt_core.h
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xDAFA0000u + static_cast<u32>(s) * 0x125u;
        Rng rng(seed);
        extra::FootstoolAgtFrameInput trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusFall;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            extra::FootstoolAgtFrameInput& in = trace[i];
            in.frame = f;
            in.selfSlot = 0;
            in.status = pickDrillStatus(rng);
            in.hitstun = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 20));
            in.airborne = rng.coin(55u) ? 1 : 0;
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.attackActive = rng.coin(25u) ? 1 : 0;
            in.hitDealt = rng.coin(25u) ? 1 : 0;
            in.hitDealtTarget = static_cast<s8>(rng.intRange(1, 3));
            in.x = pickCoordFloat(rng);
            in.y = pickCoordFloat(rng);
            in.vx = pickCoordFloat(rng);
            in.vy = pickCoordFloat(rng);
            in.buttons = rng.next();
            in.triggerButtons = rng.next();
            in.statusFlags0 = rng.next();
            in.laBasic81 = rng.intRange(-2, 10);
            in.laBasic82 = rng.intRange(-2, 35);
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kFaMaxEvents ? static_cast<int>(in.eventCount) : extra::kFaMaxEvents;
            s16 cur = prevSt;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = cur;
                in.events[k].status = pickDrillStatus(rng);
                in.events[k].flags = rng.next();
                cur = in.events[k].status;
            }
            in.opponentCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int oLim = in.opponentCount < extra::kFaMaxOpponents ? static_cast<int>(in.opponentCount)
                                                                 : extra::kFaMaxOpponents;
            for (int o = 0; o < oLim; o++)
            {
                extra::FaOpponentView& ov = in.opponents[o];
                ov.slot = static_cast<s8>(o + 1);
                ov.status = pickDrillStatus(rng);
                ov.prevStatus = pickDrillStatus(rng);
                ov.airborne = rng.coin(50u) ? 1 : 0;
                ov.outOfPlay = rng.coin(10u) ? 1 : 0;
                ov.hitReceived = rng.coin(30u) ? 1 : 0;
                ov.shieldReceived = rng.coin(15u) ? 1 : 0;
                ov.lastReceivedOther = static_cast<s8>(rng.intRange(-1, 2));
                ov.x = in.x + rng.floatRange(-30.0f, 30.0f);
                ov.y = in.y + rng.floatRange(-30.0f, 30.0f);
                ov.eventCount = static_cast<u8>(rng.u32Range(0u, 4u));
                for (int k = 0; k < static_cast<int>(ov.eventCount); k++)
                {
                    ov.events[k].prev = pickDrillStatus(rng);
                    ov.events[k].status = pickDrillStatus(rng);
                }
            }
            prevSt = in.status;
        }
        FootstoolPred pred;
        if (!verifyWithShrink("drill_footstool_agt", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::FootstoolAgtState fresh;
        extra::footstoolAgtReset(fresh);
        extra::footstoolAgtReset(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::FootstoolAgtState)));
    }

    NOTE("%d frames across Floorhug & Footstool/AGT cores", totalFrames);
}

// ---- Shrinking stateful fuzzers for ALL 5 challenge_*_core.h + drill_hud_core.h ----

TEST(fuzz_challenges, all_five_challenge_cores_and_drill_hud_state_machine)
{
    const int kSeeds = 25;
    const int kSteps = 128;
    int totalFrames = 0;
    const extra::StageGeometry bf = makeBfStage();
    const extra::StageGeometry fd = makeFdStage();
    extra::StageGeometry badGeom;
    memset(&badGeom, 0, sizeof(badGeom));

    // 11. challenge_cancel_sprint_core.h
    static const int kCsFighters[] = {extra::kCsFtFox, extra::kCsFtFalco, extra::kCsFtWolf, extra::kCsFtNess,
                                      extra::kCsFtLucas, extra::kCsFtMewtwo, extra::kCsFtLucario, 0x00, -1};
    {
        extra::CancelSprintState empty;
        extra::cancelSprintResetAll(empty);
        CHECK_EQ(0u, extra::cancelSprintRatePct(empty));
        CHECK_EQ(0.0f, extra::cancelSprintAvgFrames(empty));
    }
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xC1C50000u + static_cast<u32>(s) * 0x131u;
        Rng rng(seed);
        extra::ChallengeFrame trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        int ft = kCsFighters[s % 9];
        s16 prevSt = game::kStatusWait;

        for (int i = 0; i < kSteps; i++)
        {
            if (rng.coin(6u))
            {
                ft = kCsFighters[rng.next() % 9u];
            }
            f += 1;
            extra::ChallengeFrame& in = trace[i];
            in.valid = 1;
            in.frame = f;
            in.ftKind = ft;
            in.status = pickDrillStatus(rng);
            in.motionKind = rng.coin(40u) ? static_cast<s16>(rng.intRange(0x62, 0x66))
                                          : static_cast<s16>(rng.intRange(-1, 0x80));
            in.hitstun = static_cast<s16>(rng.coin(85u) ? 0 : rng.intRange(1, 15));
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.groups = rng.coin(50u) ? ((1u << extra::kCsGroupJumpGround) | (1u << extra::kCsGroupJumpAir)) : 0u;
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kChallengeMaxEvents ? static_cast<int>(in.eventCount)
                                                                 : extra::kChallengeMaxEvents;
            s16 cur = prevSt;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = cur;
                in.events[k].status = pickDrillStatus(rng);
                in.events[k].motionKind = in.motionKind;
                cur = in.events[k].status;
            }
            prevSt = in.status;
        }
        CancelSprintPred pred;
        if (!verifyWithShrink("challenge_cancel_sprint", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::CancelSprintState fresh;
        extra::cancelSprintResetAll(fresh);
        extra::cancelSprintResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::CancelSprintState)));
    }

    // 12. challenge_flow_course_core.h
    {
        extra::FlowCourseState uninit;
        extra::flowCourseResetAll(uninit);
        extra::ChallengeFrame dummy;
        memset(&dummy, 0, sizeof(dummy));
        CHECK(!extra::flowCourseStep(uninit, dummy));
    }
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xC2FC0000u + static_cast<u32>(s) * 0x137u;
        Rng rng(seed);
        FlowStepEv trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        s16 prevSt = game::kStatusDash;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            FlowStepEv& ev = trace[i];
            ev.geomMode = rng.coin(6u) ? static_cast<u8>(rng.u32Range(1u, 3u)) : 0u;
            ev.snapToGate = rng.coin(40u) ? 1 : 0;
            extra::ChallengeFrame& in = ev.cf;
            in.valid = 1;
            in.frame = f;
            in.status = pickDrillStatus(rng);
            in.hitstun = static_cast<s16>(rng.coin(90u) ? 0 : rng.intRange(1, 12));
            in.airborne = rng.coin(45u) ? 1 : 0;
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.lr = rng.coin(50u) ? 1.0f : -1.0f;
            in.vx = pickCoordFloat(rng);
            in.x = pickCoordFloat(rng);
            in.y = pickCoordFloat(rng);
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kChallengeMaxEvents ? static_cast<int>(in.eventCount)
                                                                 : extra::kChallengeMaxEvents;
            s16 cur = prevSt;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = cur;
                in.events[k].status = pickDrillStatus(rng);
                cur = in.events[k].status;
            }
            prevSt = in.status;
        }
        FlowPred pred;
        pred.bf = bf;
        pred.fd = fd;
        pred.bad = badGeom;
        if (!verifyWithShrink("challenge_flow_course", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::FlowCourseState fresh;
        extra::flowCourseResetAll(fresh);
        extra::flowCourseResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::FlowCourseState)));
    }

    // 13. challenge_reaction_techchase_core.h
    {
        extra::ReactionTechchaseState rNull;
        extra::reactionTechchaseResetAll(rNull, NULL, 0);
        extra::reactionLabPushSample(rNull, 0, extra::kCueTechNeutral);
        CHECK_EQ(1u, rNull.out.rlCount);
        CHECK_EQ(1u, static_cast<u32>(rNull.out.rlLastFrames));
        CHECK_EQ(0u, rNull.out.rlRingCount);

        u16 ring[extra::kReactionRingCap];
        extra::reactionTechchaseResetAll(rNull, ring, 200);
        CHECK_EQ(static_cast<u16>(extra::kReactionRingCap), rNull.ringCap);
    }
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xC3470000u + static_cast<u32>(s) * 0x139u;
        Rng rng(seed);
        RtStepEv trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            for (int p = 0; p < 2; p++)
            {
                extra::ChallengeFrame& cf = trace[i].frames[p];
                cf.valid = 1;
                cf.frame = f;
                cf.entryId = 0x10000 + p;
                cf.status = pickDrillStatus(rng);
                cf.motionKind = rng.coin(30u) ? static_cast<s16>(extra::kRtMotPassiveStandF)
                                              : static_cast<s16>(extra::kRtMotPassiveStandB);
                cf.hitstun = static_cast<s16>(rng.coin(80u) ? 0 : rng.intRange(1, 15));
                cf.actionable = rng.coin(45u) ? 1 : 0;
                cf.outOfPlay = rng.coin(5u) ? 1 : 0;
                cf.triggerButtons = rng.coin(35u) ? rng.next() : 0u;
                cf.lr = rng.coin(50u) ? 1.0f : -1.0f;
                cf.vx = pickCoordFloat(rng);
                cf.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
                int lim = cf.eventCount < extra::kChallengeMaxEvents ? static_cast<int>(cf.eventCount)
                                                                     : extra::kChallengeMaxEvents;
                for (int k = 0; k < lim; k++)
                {
                    cf.events[k].prev = pickDrillStatus(rng);
                    cf.events[k].status = pickDrillStatus(rng);
                    cf.events[k].motionKind = cf.motionKind;
                }
            }
        }
        ReactionPred pred;
        pred.cap = (s % 4 == 0) ? 8 : static_cast<u16>(extra::kReactionRingCap);
        if (!verifyWithShrink("challenge_reaction_techchase", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::ReactionTechchaseState fresh;
        extra::reactionTechchaseResetAll(fresh, pred.ring, pred.cap);
        extra::reactionTechchaseResetAll(pred.finalSt, pred.ring, pred.cap);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::ReactionTechchaseState)));
    }

    // 14. challenge_recovery_floorhug_core.h
    {
        Rng grng(0xC44F0001u);
        for (int i = 0; i < 120; i++)
        {
            float ox = grng.coin(20u) ? makeNaN() : grng.floatRange(-100.0f, 100.0f);
            float oy = grng.coin(20u) ? makeNaN() : (grng.coin(20u) ? makeInf(grng.coin(50u)) : grng.floatRange(-50.0f, 100.0f));
            float cw = grng.coin(20u) ? makeNaN() : grng.floatRange(-50.0f, 100.0f);
            float ch = grng.coin(20u) ? makeNaN() : grng.floatRange(-50.0f, 100.0f);
            extra::RecoveryGuideGeom out;
            bool ok = extra::computeRecoveryGuideGeom(bf, ox, oy, cw, ch, out);
            CHECK(ok && out.valid == 1);
            for (int sd = 0; sd < 2; sd++)
            {
                const extra::RecoveryLedgeGuide& lg = out.sides[sd];
                CHECK(isFiniteFloat(lg.grabMinX) && isFiniteFloat(lg.grabMaxX) && lg.grabMinX <= lg.grabMaxX);
                CHECK(isFiniteFloat(lg.grabMinY) && isFiniteFloat(lg.grabMaxY) && lg.grabMinY <= lg.grabMaxY);
                CHECK(isFiniteFloat(lg.sweetMinX) && isFiniteFloat(lg.sweetMaxX) && lg.sweetMinX <= lg.sweetMaxX);
                CHECK(isFiniteFloat(lg.sweetCeilY));
            }
        }
        extra::RecoveryGuideGeom badOut;
        CHECK(!extra::computeRecoveryGuideGeom(badGeom, 0.0f, 9.0f, 10.0f, 10.0f, badOut));
    }
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xC44F1000u + static_cast<u32>(s) * 0x143u;
        Rng rng(seed);
        RecFhStepEv trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            RecFhStepEv& ev = trace[i];
            ev.geomPick = (i % 19 == 0) ? 2u : static_cast<u8>(i % 2);
            if (rng.coin(5u))
            {
                ev.fhOp = 3;
            }
            else if (rng.coin(22u))
            {
                ev.fhOp = rng.coin(30u) ? 2 : 1;
                ev.fhOutcome = static_cast<u8>(rng.u32Range(1u, 6u));
                ev.fhSaved = static_cast<s16>(rng.intRange(-2, 30));
            }
            extra::ChallengeFrame& in = ev.cf;
            in.valid = 1;
            in.frame = f;
            in.status = pickDrillStatus(rng);
            in.hitstun = static_cast<s16>(rng.coin(80u) ? 0 : rng.intRange(1, 20));
            in.xluFrames = static_cast<s16>(rng.intRange(-2, 31));
            in.airborne = rng.coin(60u) ? 1 : 0;
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.ledgeGrabs = static_cast<u8>(rng.u32Range(0u, 9u));
            in.x = rng.floatRange(-150.0f, 150.0f);
            in.y = rng.floatRange(-80.0f, 60.0f);
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kChallengeMaxEvents ? static_cast<int>(in.eventCount)
                                                                 : extra::kChallengeMaxEvents;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = pickDrillStatus(rng);
                in.events[k].status = pickDrillStatus(rng);
            }
        }
        RecFhPred pred;
        pred.bf = bf;
        pred.fd = fd;
        pred.bad = badGeom;
        if (!verifyWithShrink("challenge_recovery_floorhug", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::RecoveryFloorhugState fresh;
        extra::recoveryFloorhugResetAll(fresh);
        extra::recoveryFloorhugResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::RecoveryFloorhugState)));
    }

    // 15. challenge_snake_recovery_core.h
    {
        static const float kStacks[] = {-100.0f, -0.5f, 0.0f, 0.4f, 0.6f, 3.0f, 6.0f, 7.0f, 100.0f, 10000.0f};
        for (u32 i = 0; i < sizeof(kStacks) / sizeof(kStacks[0]); i++)
        {
            CHECK(extra::snkClampStacks(kStacks[i]) <= extra::kSnkMaxCypherStacks);
        }
    }
    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xC55E0000u + static_cast<u32>(s) * 0x149u;
        Rng rng(seed);
        extra::ChallengeFrame trace[kSteps];
        memset(trace, 0, sizeof(trace));
        s32 f = rng.intRange(0, 10000);
        float dmg = 0.0f;

        for (int i = 0; i < kSteps; i++)
        {
            f += 1;
            if (rng.coin(20u))
            {
                dmg += rng.floatRange(1.0f, 18.0f);
                if (dmg > 999.0f)
                {
                    dmg = 0.0f;
                }
            }
            extra::ChallengeFrame& in = trace[i];
            in.valid = 1;
            in.frame = f;
            in.ftKind = rng.coin(90u) ? static_cast<int>(extra::kSnkFtSnake) : 0x06;
            in.status = pickDrillStatus(rng);
            in.hitstun = static_cast<s16>(rng.coin(60u) ? 0 : rng.intRange(1, 20));
            in.airborne = rng.coin(65u) ? 1 : 0;
            in.outOfPlay = rng.coin(5u) ? 1 : 0;
            in.cypherLockout = rng.coin(50u) ? 1 : 0;
            in.opponentDealtHit = rng.coin(15u) ? 1 : 0;
            in.x = rng.floatRange(-180.0f, 180.0f);
            in.y = rng.floatRange(-100.0f, 120.0f);
            in.damage = dmg;
            in.cypherStacks = rng.floatRange(-2.0f, 10.0f);
            in.eventCount = static_cast<u8>(rng.u32Range(0u, 10u));
            int lim = in.eventCount < extra::kChallengeMaxEvents ? static_cast<int>(in.eventCount)
                                                                 : extra::kChallengeMaxEvents;
            for (int k = 0; k < lim; k++)
            {
                in.events[k].prev = pickDrillStatus(rng);
                in.events[k].status = pickDrillStatus(rng);
            }
        }
        SnakePred pred;
        pred.bf = bf;
        pred.bad = badGeom;
        if (!verifyWithShrink("challenge_snake_recovery", seed, trace, kSteps, pred))
        {
            break;
        }
        totalFrames += kSteps;
        extra::SnakeRecoveryState fresh;
        extra::snakeRecoveryResetAll(fresh);
        extra::snakeRecoveryResetAll(pred.finalSt);
        CHECK_EQ(0, memcmp(&fresh, &pred.finalSt, sizeof(extra::SnakeRecoveryState)));
    }

    // 16. drill_hud_core.h state machine under mode switching, retries, timer ticks, and all 15 drills.
    {
        Rng hrng(0xD14D0001u);
        extra::LedgeCoreState lcLedge;
        extra::WdCoreState lcWd;
        extra::LcCoreState lcLc;
        extra::FloatDjcSlot lcFd;
        extra::PsSlot lcPs;
        extra::FootstoolAgtState lcFa;
        extra::RarState lcRar;
        extra::DacusState lcDacus;
        extra::BReverseState lcBrev;
        extra::CancelSprintState lcCs;
        extra::FlowCourseState lcFc;
        extra::ReactionTechchaseState lcRt;
        extra::RecoveryFloorhugState lcRf;
        extra::SnakeRecoveryState lcSnk;
        u16 rtRing[extra::kReactionRingCap];

        extra::ledgeCoreResetAll(lcLedge);
        extra::wdCoreResetAll(lcWd);
        extra::lcCoreResetAll(lcLc);
        extra::floatDjcResetAll(lcFd);
        extra::psResetAll(lcPs);
        extra::footstoolAgtReset(lcFa);
        extra::rarReset(lcRar);
        extra::dacusReset(lcDacus);
        extra::breverseReset(lcBrev);
        extra::cancelSprintResetAll(lcCs);
        extra::flowCourseResetAll(lcFc);
        extra::reactionTechchaseResetAll(lcRt, rtRing, extra::kReactionRingCap);
        extra::recoveryFloorhugResetAll(lcRf);
        extra::snakeRecoveryResetAll(lcSnk);

        extra::DrillEngineFeed feed;
        memset(&feed, 0, sizeof(feed));
        feed.ledge = &lcLedge;
        feed.wd = &lcWd;
        feed.lc = &lcLc;
        feed.fd = &lcFd;
        feed.ps = &lcPs;
        feed.fa = &lcFa;

        static const u8 kHudDrills[] = {
            drills::kDrillLedgedash, drills::kDrillWavedash, drills::kDrillLCancel,
            drills::kDrillHoverFloat, drills::kDrillPowershield, drills::kDrillFootstoolAgt
        };
        for (u32 di = 0u; di < sizeof(kHudDrills) / sizeof(kHudDrills[0]); di++)
        {
            u8 d = kHudDrills[di];
            extra::DrillHudState hud;
            extra::drillHudInitMode(hud, d, static_cast<u16>(hrng.u32Range(0u, 5u)),
                                    static_cast<u8>(hrng.u32Range(0u, 5u)));
            extra::drillHudSyncBaselines(hud, feed);

            for (int step = 0; step < 60; step++)
            {
                if (hrng.coin(8u))
                {
                    extra::drillHudCycleMode(hud);
                    extra::drillHudSyncBaselines(hud, feed);
                }
                else if (hrng.coin(8u))
                {
                    extra::drillHudRetry(hud);
                    extra::drillHudSyncBaselines(hud, feed);
                }

                lcLedge.seq++;
                lcLedge.last.outcome = static_cast<u8>(hrng.u32Range(1u, 7u));
                lcLedge.last.galint = static_cast<s16>(hrng.intRange(-10, 20));
                lcWd.seq++;
                lcWd.last.outcome = static_cast<u8>(hrng.u32Range(1u, 5u));
                lcWd.last.kind = static_cast<u8>(hrng.u32Range(1u, 2u));
                lcWd.last.jumpsquatToDodge = static_cast<s16>(hrng.intRange(1, 10));
                lcWd.last.airdodgeAirFrames = static_cast<s16>(hrng.intRange(1, 10));
                lcWd.last.angleDeg = hrng.floatRange(0.0f, 90.0f);
                lcLc.seq++;
                lcLc.stats.total++;
                lcLc.last.outcome = static_cast<u8>(hrng.u32Range(1u, 6u));
                lcLc.last.pressFrame = static_cast<s16>(hrng.intRange(1, 7));
                lcFd.stats.fcAttempts++;
                lcFd.last.fcOutcome = static_cast<u8>(hrng.u32Range(1u, 3u));
                lcPs.stats.attempts++;
                lcPs.last.outcome = static_cast<u8>(hrng.u32Range(1u, 5u));
                lcPs.last.windowFrame = static_cast<s16>(hrng.intRange(1, 3));
                lcFa.footstoolCount++;
                lcFa.agtCount++;
                lcFa.lockCount += hrng.coin(50u) ? 1u : 0u;
                lcFa.lastFootstool.outcome = static_cast<u8>(hrng.u32Range(1u, 4u));
                lcFa.lastAgt.throwFrame = static_cast<u8>(hrng.u32Range(1u, 6u));
                lcRar.attempts++;
                lcRar.last.outcome = static_cast<u8>(hrng.u32Range(1u, 5u));
                lcDacus.attempts++;
                lcDacus.last.outcome = static_cast<u8>(hrng.u32Range(1u, 4u));
                lcBrev.attempts++;
                lcBrev.last.outcome = static_cast<u8>(hrng.u32Range(1u, 4u));
                lcCs.out.attempts++;
                lcCs.out.lastSuccess = hrng.coin(60u) ? 1 : 0;
                lcCs.out.lastFrames = static_cast<u16>(hrng.u32Range(1u, 8u));
                lcFc.out.coursesCompleted++;
                lcFc.out.currentElapsed = hrng.u32Range(60u, 600u);
                lcRt.out.rlCount++;
                lcRt.out.rlLastFrames = static_cast<u16>(hrng.u32Range(10u, 40u));
                lcRt.out.tcEscapes++;
                lcRt.out.tcLastTightness = static_cast<u16>(hrng.u32Range(0u, 15u));
                lcRf.out.recAttempts++;
                lcRf.out.recLastGrade = static_cast<u8>(hrng.u32Range(1u, 4u));
                lcRf.out.fhReps++;
                lcRf.lastFhOutcome = static_cast<u8>(hrng.u32Range(1u, 6u));
                lcSnk.out.refreshCount++;
                lcSnk.out.loopChain = static_cast<u16>(hrng.u32Range(1u, 8u));
                lcSnk.out.lastSelfHitKind = static_cast<u8>(hrng.u32Range(1u, 3u));

                feed.autoLCancel = hrng.coin(15u);
                feed.ineligibleFighter = hrng.coin(15u);

                extra::drillHudStep(hud, feed);
                extra::drillHudTickTimer(hud);

                CHECK(hud.mode < extra::kDrillModeCount);
                CHECK(hud.freePipCount <= extra::kDrillFreePips);
                CHECK(hud.repsHit <= hud.repsDone);
                CHECK(hud.totalHit <= hud.totalAtt);
                CHECK(hud.streak <= hud.bestStreak);
                CHECK(hud.timerFrames <= extra::kDrillTimedFrames);
                CHECK(memchr(hud.lastFeedback, '\0', sizeof(hud.lastFeedback)) != NULL);

                char hi[extra::kDrillHighlightBuf];
                memset(hi, 0x7F, sizeof(hi));
                extra::drillHudFormatHighlight(hud, hi, sizeof(hi));
                CHECK(memchr(hi, '\0', sizeof(hi)) != NULL);
            }
        }
    }

    NOTE("%d frames across all 5 challenge cores + 15-drill HUD fuzz", totalFrames);
}
