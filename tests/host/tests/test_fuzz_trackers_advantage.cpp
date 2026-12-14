// Stateful property-based and adversarial fuzzer suite for fighter trackers,
// frame advantage exchanges, and the overhead timing meter / timing bar.
//
// Includes a deterministic seeded PRNG (`FuzzRng`) and delta-debugging trace
// minimizer (`shrinkSequence`) that reduces failing event sequences to a
// minimal reproducer on failure.
#define TM_MODULE_MAIN 1

#include <ft/ft_entry_manager.h>
#include <ft/ft_manager.h>
#include <math.h>
#include <so/anim/so_anim_cmd_event_presenter.h>
#include <so/collision/so_collision_attack_module_impl.h>
#include <so/event/so_event_manage_module_impl.h>
#include <so/event/so_event_system.h>
#include <so/status/so_status_event_presenter.h>
#include <stdio.h>
#include <string.h>

#include "extra/drill_hud_core.h"
#include "extra/input_timing_bar_core.h"
#include "host/fakes.h"
#include "host/mem.h"
#include "host/prop.h"
#include "host/test.h"
#include "main/game/advantage.h"
#include "main/game/overlays.h"
#include "main/game/status_ids.h"
#include "main/game/tracker.h"
#include "shared/game/mem.h"

extern ftEntryManager* g_ftEntryManager;
extern ftManager* g_ftManager;

namespace tm {
namespace game {
    // Real tracker.cpp symbols linked from test_tracker_swap.cpp.
    s32 tracker_under_test_frame();
    const Tracked* tracker_under_test_tracked(int i);
}
}

namespace {
    static void* fuzz_adv_allocNetworkZero(u32 bytes)
    {
        void* p = host::mem::alloc(bytes, 16);
        if (p != NULL)
        {
            memset(p, 0, bytes);
        }
        return p;
    }

    static void fuzz_adv_freeNetworkSlot(void** slot)
    {
        if (slot != NULL)
        {
            *slot = NULL;
        }
    }
}

// Compile the real advantage.cpp wired directly to the real tracker.cpp under test.
#define trackerFrame() tracker_under_test_frame()
#define tracked(i) tracker_under_test_tracked(i)
#define allocNetworkZero fuzz_adv_allocNetworkZero
#define freeNetworkSlot fuzz_adv_freeNetworkSlot
#define advantageAttach fuzz_advantageAttach
#define advantageDetach fuzz_advantageDetach
#define advantageReset fuzz_advantageReset
#define advantageSetTolerance fuzz_advantageSetTolerance
#define advantageFrame fuzz_advantageFrame
#define lastAdvantage fuzz_lastAdvantage
#include "main/game/advantage.cpp"
#undef lastAdvantage
#undef advantageFrame
#undef advantageSetTolerance
#undef advantageReset
#undef advantageDetach
#undef advantageAttach
#undef freeNetworkSlot
#undef allocNetworkZero
#undef tracked
#undef trackerFrame

namespace {
    using namespace tm;
    using host::prop::isFiniteFloat;
    using host::prop::makeInf;
    using host::prop::makeNaN;

    // ---- Deterministic seeded PRNG & delta-debugging sequence shrinker ----

    struct FuzzRng {
        u32 seed;
        u32 state;

        explicit FuzzRng(u32 s) : seed(s), state(s != 0u ? s : 0x9E3779B9u)
        {
        }

        u32 next()
        {
            u32 x = state;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            state = x;
            return x;
        }

        u32 u32Range(u32 lo, u32 hi)
        {
            if (hi <= lo)
            {
                return lo;
            }
            u32 span = hi - lo + 1u;
            if (span == 0u)
            {
                return next();
            }
            return lo + (next() % span);
        }

        int intRange(int lo, int hi)
        {
            if (hi <= lo)
            {
                return lo;
            }
            u32 span = static_cast<u32>(hi - lo) + 1u;
            return lo + static_cast<int>(next() % span);
        }

        bool coin(u32 pctTrue = 50u)
        {
            return (next() % 100u) < pctTrue;
        }

        float float01()
        {
            return static_cast<float>(next() & 0x00FFFFFFu) / 16777216.0f;
        }

        float floatRange(float lo, float hi)
        {
            return lo + (hi - lo) * float01();
        }

        float adversarialFloat(bool allowNonFinite)
        {
            if (allowNonFinite && coin(15u))
            {
                u32 pick = next() % 3u;
                if (pick == 0u)
                {
                    return makeNaN();
                }
                return makeInf(pick == 1u);
            }
            if (coin(30u))
            {
                static const float kEdges[] = {
                    0.0f, -0.0f, 1e-6f, -1e-6f, 2.99f, 3.0f, 3.01f, -3.0f, 100.0f, -100.0f, 1e6f, -1e6f, 1e30f, -1e30f
                };
                return kEdges[next() % (sizeof(kEdges) / sizeof(kEdges[0]))];
            }
            return floatRange(-200.0f, 200.0f);
        }

        s16 pickInterestingStatus()
        {
            static const s16 kStatuses[] = {
                game::kStatusWait,        game::kStatusWalk,        game::kStatusDash,
                game::kStatusRun,         game::kStatusTurnDash,    game::kStatusJumpSquat,
                game::kStatusJump,        game::kStatusJumpAerial,  game::kStatusFall,
                game::kStatusSquat,       game::kStatusSquatWait,   game::kStatusLanding,
                game::kStatusLandingLight, game::kStatusLandingAttackAir, game::kStatusLandingFallSpecial,
                game::kStatusGuardOn,     game::kStatusGuard,       game::kStatusGuardOff,
                game::kStatusGuardDamage, game::kStatusEscape,      game::kStatusEscapeF,
                game::kStatusEscapeB,     game::kStatusEscapeAir,   game::kStatusAttack,
                game::kStatusAttackLw3,   game::kStatusAttackAir,   game::kStatusCatch,
                game::kStatusCatchPull,   game::kStatusThrow,       game::kStatusCapturePulled,
                game::kStatusDamage,      game::kStatusDamageAir,   game::kStatusDamageFly,
                game::kStatusDamageFlyRoll, game::kStatusDamageFall, game::kStatusDown,
                game::kStatusDownDamage,  game::kStatusDownReflectLr, game::kStatusPassive,
                game::kStatusItemThrow,   game::kStatusDead,        game::kStatusRebirth,
                game::kStatusStandby,     game::kStatusSpecialN,    game::kStatusSpecialLw
            };
            if (coin(85u))
            {
                return kStatuses[next() % (sizeof(kStatuses) / sizeof(kStatuses[0]))];
            }
            return static_cast<s16>(intRange(-2, 0x130));
        }
    };

    // Minimizes `seq[0..len-1]` in place while `fails(seq, curLen)` remains true.
    // Uses ddmin-style chunk removal followed by single-element deletion to a
    // fixed point (bounded in memory by `kMaxShrinkLen`).
    enum { kMaxShrinkLen = 256 };

    template <typename EventT, typename PredT>
    int shrinkSequence(EventT* seq, int len, PredT& fails)
    {
        if (len <= 1 || len > kMaxShrinkLen || !fails(seq, len))
        {
            return len;
        }
        EventT scratch[kMaxShrinkLen];
        int curLen = len;

        // Phase 1: Binary chunk deletion (granularity n = 2, 4, 8, ...).
        int chunk = curLen / 2;
        while (chunk >= 1 && curLen > 1)
        {
            bool removedAny = false;
            for (int pos = 0; pos < curLen;)
            {
                int dropEnd = pos + chunk;
                if (dropEnd > curLen)
                {
                    dropEnd = curLen;
                }
                int candLen = curLen - (dropEnd - pos);
                if (candLen <= 0)
                {
                    break;
                }
                if (pos > 0)
                {
                    memcpy(scratch, seq, sizeof(EventT) * static_cast<size_t>(pos));
                }
                if (dropEnd < curLen)
                {
                    memcpy(scratch + pos, seq + dropEnd, sizeof(EventT) * static_cast<size_t>(curLen - dropEnd));
                }
                if (fails(scratch, candLen))
                {
                    memcpy(seq, scratch, sizeof(EventT) * static_cast<size_t>(candLen));
                    curLen = candLen;
                    removedAny = true;
                }
                else
                {
                    pos += chunk;
                }
            }
            if (!removedAny)
            {
                chunk /= 2;
            }
            else if (chunk > curLen / 2)
            {
                chunk = curLen / 2;
            }
        }

        // Phase 2: Single-element deletion to a fixed point.
        bool changed = true;
        while (changed && curLen > 1)
        {
            changed = false;
            for (int i = curLen - 1; i >= 0 && curLen > 1; i--)
            {
                if (i > 0)
                {
                    memcpy(scratch, seq, sizeof(EventT) * static_cast<size_t>(i));
                }
                if (i + 1 < curLen)
                {
                    memcpy(scratch + i, seq + i + 1, sizeof(EventT) * static_cast<size_t>(curLen - i - 1));
                }
                if (fails(scratch, curLen - 1))
                {
                    memcpy(seq, scratch, sizeof(EventT) * static_cast<size_t>(curLen - 1));
                    curLen--;
                    changed = true;
                }
            }
        }
        return curLen;
    }

    // ---- Live tracker.cpp world helpers ----

    struct FuzzFighterUnit {
        bool alive;
        int slotIdx;
        int playerNo;
        int entryId;
        u32 taskId;
        s16 manageId;
        host::fakes::FakeFighter* ff;
        Fighter* fighter;
        soEventManageModuleImpl* eventMod;
        soEventManager* eventMgr;
        ftEntry* entry;
        bool isPartner;
    };

    static void setupFuzzTrackerWorld()
    {
        host::mem::clearArena();
        host::fakes::reset();
        soEventSystem::getInstance()->reset();
        g_ftEntryManager = host::mem::make<ftEntryManager>();
        g_ftEntryManager->reset();
        g_ftManager = host::mem::make<ftManager>();
        soEventManager* mgrEvents = host::mem::make<soEventManager>();
        mgrEvents->reset();
        g_ftManager->m_eventManageModule.m_manageID = 3;
        soEventSystem::getInstance()->registerManager(3, mgrEvents);
        g_ftManager->ftOutsideEventObserver::addObserver(3, -1);
        for (int p = 0; p < game::kMaxFighters; p++)
        {
            host::fakes::setPlayer(p, static_cast<u8>(p == 0 ? 0 : 7), static_cast<u8>(p < 2 ? p : 3), 0, 0);
        }
        game::trackerAttach();
    }

    static FuzzFighterUnit spawnFighterUnit(int slotIdx, int playerNo, int entryId, u32 taskId, s16 manageId,
                                            ftEntry* shareEntry = NULL)
    {
        host::fakes::FakeFighter& ff = host::fakes::addFighter();
        FuzzFighterUnit u;
        memset(&u, 0, sizeof(u));
        u.alive = true;
        u.slotIdx = slotIdx;
        u.playerNo = playerNo;
        u.entryId = entryId;
        u.taskId = taskId;
        u.manageId = manageId;
        u.ff = &ff;
        u.fighter = ff.fighter;
        u.fighter->m_taskId = taskId;
        u.eventMod = host::mem::make<soEventManageModuleImpl>();
        u.eventMod->m_manageID = manageId;
        ff.modules->m_eventManageModule = u.eventMod;
        ff.modules->m_collisionAttackModule = host::mem::make<soCollisionAttackModuleImpl>();
        u.eventMgr = host::mem::make<soEventManager>();
        u.eventMgr->reset();
        soEventSystem::getInstance()->registerManager(manageId, u.eventMgr);

        soStatusEventObserver* fs = static_cast<soStatusEventObserver*>(u.fighter);
        soAnimCmdEventObserver* fa = static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(u.fighter));
        fs->m_unitID = 4;
        fs->addObserver(manageId, -1);
        fa->m_unitID = 5;
        fa->addObserver(manageId, 0);

        if (shareEntry == NULL)
        {
            ftEntry* e = host::mem::make<ftEntry>();
            e->m_entryId = entryId;
            e->m_playerNo = playerNo;
            e->m_activeInstanceIndex = 0;
            e->m_instances[0].m_fighter = u.fighter;
            e->m_owner = host::mem::make<ftOwner>();
            g_ftEntryManager->setSlot(slotIdx, e);
            u.entry = e;
            u.isPartner = false;
        }
        else
        {
            shareEntry->m_instances[1].m_fighter = u.fighter;
            shareEntry->m_subFighter = u.fighter;
            u.entry = shareEntry;
            u.isPartner = true;
        }
        return u;
    }

    static void fireUnitStatus(FuzzFighterUnit& u, int prevStatus, int newStatus, SituationKind sit)
    {
        if (!u.alive || u.ff == NULL || u.eventMgr == NULL)
        {
            return;
        }
        u.ff->status = newStatus;
        u.ff->situation->m_kind = sit;
        soStatusEventObserver* fighterObs = static_cast<soStatusEventObserver*>(u.fighter);
        for (int s = 0; s < soEventManager::kMaxSlots; s++)
        {
            void* p = u.eventMgr->m_units[4].slots[s];
            if (p != NULL && p != static_cast<void*>(fighterObs))
            {
                static_cast<soStatusEventObserver*>(p)->notifyEventChangeStatus(newStatus, prevStatus, NULL,
                                                                                u.fighter->m_moduleAccesser);
            }
        }
    }

    static void fireUnitAnimCmd(FuzzFighterUnit& u, u8 group, u8 type, bool nullCmd)
    {
        if (!u.alive || u.ff == NULL || u.eventMgr == NULL)
        {
            return;
        }
        acAnimCmd* cmd = host::mem::make<acAnimCmd>();
        if (nullCmd)
        {
            cmd->m_cmd = NULL;
        }
        else
        {
            acAnimCmdConv* conv = host::mem::make<acAnimCmdConv>();
            conv->group = group;
            conv->type = type;
            cmd->m_cmd = conv;
        }
        soAnimCmdEventObserver* fighterObs =
            static_cast<soAnimCmdEventObserver*>(static_cast<StageObject*>(u.fighter));
        for (int s = 0; s < soEventManager::kMaxSlots; s++)
        {
            void* p = u.eventMgr->m_units[5].slots[s];
            if (p != NULL && p != static_cast<void*>(fighterObs))
            {
                static_cast<soAnimCmdEventObserver*>(p)->notifyEventAnimCmd(cmd, u.fighter->m_moduleAccesser, 0);
            }
        }
    }

    // ---- 1. Tracker stateful fuzz step & predicate ----

    enum TrackerOpKind {
        kTrkOpNormal = 0,
        kTrkOpBurst = 1,
        kTrkOpFloorhug = 2,
        kTrkOpSuspendResumeKeep = 3,
        kTrkOpSuspendResumeForget = 4,
        kTrkOpPauseToggle = 5,
        kTrkOpCleanRemoveP3 = 6,
        kTrkOpAbruptDropP3 = 7,
        kTrkOpTransformSwapP2 = 8
    };

    struct TrackerStepSpec {
        u8 op;
        u8 padOnlyHandover;
        u8 burstCount[2];
        s16 burstSt[2][12];
        s16 endStatus[2];
        u8 endAir[2];
        s16 hitlag[2];
        s16 rawHitstun[2];
        s16 shieldStun[2];
        u32 groups[2];
        u8 attackActive[2];
        u8 animCmdKind[2]; // 0=none, 1=allow, 2=disable, 3=unable, 4=other, 5=null
    };

    struct TrackerTracePred {
        u32 failStep;
        char reason[192];
        game::FighterFrame finalSnap[2];

        bool operator()(const TrackerStepSpec* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            memset(finalSnap, 0, sizeof(finalSnap));

            setupFuzzTrackerWorld();
            host::fakes::setPlayer(2, 0x10, 1, 0, 0); // P3 Ice Climbers

            FuzzFighterUnit p1 = spawnFighterUnit(0, 0, 0x10000, 101, 10);
            FuzzFighterUnit p2 = spawnFighterUnit(1, 1, 0x20001, 102, 11);
            FuzzFighterUnit p3Main = spawnFighterUnit(2, 2, 0x30002, 103, 12);
            FuzzFighterUnit p3Sub = spawnFighterUnit(2, 2, 0x30002, 104, 13, p3Main.entry);
            FuzzFighterUnit* pair[2] = {&p1, &p2};
            bool swappedP2Once = false;

            game::trackerStep(true);
            s32 prevFrame = -1;
            bool failed = false;

            for (int step = 0; step < len && !failed; step++)
            {
                const TrackerStepSpec& sp = seq[step];

                if (sp.op == kTrkOpSuspendResumeKeep)
                {
                    game::trackerSuspend();
                    game::trackerResume(false);
                }
                else if (sp.op == kTrkOpSuspendResumeForget)
                {
                    game::trackerSuspend();
                    game::trackerResume(true);
                }
                else if (sp.op == kTrkOpPauseToggle)
                {
                    game::trackerStep(false);
                    game::trackerStep(true);
                }
                else if (sp.op == kTrkOpCleanRemoveP3 && p3Main.alive)
                {
                    g_ftManager->notifyRemoveEntry(0x30002);
                    soEventSystem::getInstance()->removeManager(12);
                    soEventSystem::getInstance()->removeManager(13);
                    g_ftEntryManager->setSlot(2, NULL);
                    p3Main.alive = false;
                    p3Sub.alive = false;
                }
                else if (sp.op == kTrkOpAbruptDropP3 && p3Main.alive)
                {
                    // Drop entry without notifyRemoveEntry to exercise late cleanup.
                    soEventSystem::getInstance()->removeManager(12);
                    soEventSystem::getInstance()->removeManager(13);
                    g_ftEntryManager->setSlot(2, NULL);
                    p3Main.alive = false;
                    p3Sub.alive = false;
                    game::trackerStep(true);
                }
                else if (sp.op == kTrkOpTransformSwapP2 && !swappedP2Once)
                {
                    // Abrupt mid-entry instance swap (e.g. Zelda <-> Sheik transform):
                    // same entryId 0x20001 switches to a new Fighter instance & taskId.
                    FuzzFighterUnit alt = spawnFighterUnit(1, 1, 0x20001, 202, 14);
                    alt.entry->m_instances[1].m_fighter = p2.fighter;
                    p2 = alt;
                    swappedP2Once = true;
                }

                game::trackerStep(true);
                game::trackerStepRuns(true);

                for (int fIdx = 0; fIdx < 2; fIdx++)
                {
                    FuzzFighterUnit& u = *pair[fIdx];
                    int curSt = u.ff->status;
                    if (sp.op == kTrkOpFloorhug)
                    {
                        // Damage_Air -> Landing -> Wait with sticky positive hitstun!
                        fireUnitStatus(u, curSt, game::kStatusDamageAir, Situation_Air);
                        fireUnitStatus(u, game::kStatusDamageAir, game::kStatusLanding, Situation_Ground);
                        fireUnitStatus(u, game::kStatusLanding, sp.endStatus[fIdx],
                                       sp.endAir[fIdx] ? Situation_Air : Situation_Ground);
                        u.ff->hitstun = sp.rawHitstun[fIdx] > 0 ? sp.rawHitstun[fIdx] : 14;
                    }
                    else
                    {
                        int nBurst = sp.op == kTrkOpBurst ? static_cast<int>(sp.burstCount[fIdx])
                                                          : (sp.burstCount[fIdx] % 3);
                        if (nBurst > 12)
                        {
                            nBurst = 12;
                        }
                        for (int b = 0; b < nBurst; b++)
                        {
                            int nextSt = sp.burstSt[fIdx][b];
                            fireUnitStatus(u, curSt, nextSt, (b & 1) ? Situation_Air : Situation_Ground);
                            curSt = nextSt;
                        }
                        u.ff->status = sp.endStatus[fIdx];
                        u.ff->situation->m_kind = sp.endAir[fIdx] ? Situation_Air : Situation_Ground;
                        u.ff->hitstun = sp.rawHitstun[fIdx];
                    }

                    u.ff->stop->m_hitStopRealFrame = sp.hitlag[fIdx];
                    u.ff->shieldStun = sp.shieldStun[fIdx];
                    u.ff->statusModule->m_groups = sp.groups[fIdx];
                    static_cast<soCollisionAttackModuleImpl*>(u.ff->modules->m_collisionAttackModule)->m_isInflict =
                        sp.attackActive[fIdx];

                    if (sp.animCmdKind[fIdx] == 1)
                    {
                        fireUnitAnimCmd(u, 0x64, 0, false);
                    }
                    else if (sp.animCmdKind[fIdx] == 2)
                    {
                        fireUnitAnimCmd(u, 0x64, 1, false);
                    }
                    else if (sp.animCmdKind[fIdx] == 3)
                    {
                        fireUnitAnimCmd(u, 0x64, 2, false);
                    }
                    else if (sp.animCmdKind[fIdx] == 4)
                    {
                        fireUnitAnimCmd(u, 0x12, 0x0A, false);
                    }
                    else if (sp.animCmdKind[fIdx] == 5)
                    {
                        fireUnitAnimCmd(u, 0, 0, true);
                    }
                }

                if (sp.padOnlyHandover)
                {
                    // Next trackerStep hands over without a render callback.
                    game::trackerStep(true);
                }
                else
                {
                    game::trackerHandOver();
                }

                s32 now = game::tracker_under_test_frame();
                if (now < prevFrame)
                {
                    snprintf(reason, sizeof(reason), "trackerFrame regressed: %d < %d", static_cast<int>(now),
                             static_cast<int>(prevFrame));
                    failStep = static_cast<u32>(step);
                    failed = true;
                    break;
                }
                prevFrame = now;

                int expectedLive = p3Main.alive ? 4 : 2;
                if (game::trackedCount() != expectedLive)
                {
                    snprintf(reason, sizeof(reason), "trackedCount %d != expected %d", game::trackedCount(),
                             expectedLive);
                    failStep = static_cast<u32>(step);
                    failed = true;
                    break;
                }

                for (int i = 0; i < game::kMaxTracked; i++)
                {
                    const game::Tracked* t = game::tracker_under_test_tracked(i);
                    if (t == NULL)
                    {
                        continue;
                    }
                    if (!t->used)
                    {
                        snprintf(reason, sizeof(reason), "tracked(%d) returned unused slot", i);
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (t->eventCount > game::kMaxEvents)
                    {
                        snprintf(reason, sizeof(reason), "slot %d eventCount %u > kMaxEvents", i,
                                 static_cast<unsigned>(t->eventCount));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (static_cast<int>(t->eventCount) + static_cast<int>(t->eventsLost)
                        != static_cast<int>(t->cur.statusChanges))
                    {
                        snprintf(reason, sizeof(reason), "slot %d events %u+%u != statusChanges %u", i,
                                 static_cast<unsigned>(t->eventCount), static_cast<unsigned>(t->eventsLost),
                                 static_cast<unsigned>(t->cur.statusChanges));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    for (int e = 0; e < static_cast<int>(t->eventCount); e++)
                    {
                        if (t->events[e].order != static_cast<u8>(e))
                        {
                            snprintf(reason, sizeof(reason), "slot %d event[%d].order=%u", i, e,
                                     static_cast<unsigned>(t->events[e].order));
                            failStep = static_cast<u32>(step);
                            failed = true;
                            break;
                        }
                    }
                    if (failed)
                    {
                        break;
                    }
                    if (t->cur.hitlag < 0 || t->cur.hitstun < 0)
                    {
                        snprintf(reason, sizeof(reason), "slot %d negative lag/stun hl=%d hs=%d", i,
                                 static_cast<int>(t->cur.hitlag), static_cast<int>(t->cur.hitstun));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (!game::hitstunStatus(t->cur.status) && t->cur.hitstun != 0)
                    {
                        snprintf(reason, sizeof(reason), "slot %d leftover hitstun=%d in non-hitstun status 0x%x", i,
                                 static_cast<int>(t->cur.hitstun), static_cast<int>(t->cur.status));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (t->cur.actionable > 1 || t->cur.hitReceived != (t->cur.hits > 0 ? 1 : 0))
                    {
                        snprintf(reason, sizeof(reason), "slot %d bad flags act=%u hitRec=%u hits=%u", i,
                                 static_cast<unsigned>(t->cur.actionable), static_cast<unsigned>(t->cur.hitReceived),
                                 static_cast<unsigned>(t->cur.hits));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (t->cur.frame != game::kNoFrame)
                    {
                        bool hasAct = (t->actionableSince != game::kNoFrame);
                        bool hasBusy = (t->busySince != game::kNoFrame);
                        if (hasAct == hasBusy)
                        {
                            snprintf(reason, sizeof(reason), "slot %d actionableSince=%d busySince=%d not exclusive", i,
                                     static_cast<int>(t->actionableSince), static_cast<int>(t->busySince));
                            failStep = static_cast<u32>(step);
                            failed = true;
                            break;
                        }
                    }
                    if (t->lastReceived.other < -1 || t->lastReceived.other >= game::kMaxTracked)
                    {
                        snprintf(reason, sizeof(reason), "slot %d lastReceived.other=%d OOB", i,
                                 static_cast<int>(t->lastReceived.other));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (i < 2)
                    {
                        finalSnap[i] = t->cur;
                    }
                }
            }

            game::trackerDetach();
            if (!failed && game::trackedCount() != 0)
            {
                snprintf(reason, sizeof(reason), "trackerDetach left trackedCount=%d", game::trackedCount());
                failed = true;
            }
            return failed;
        }
    };

    // ---- 2. Frame Advantage stateful fuzz step & predicate ----

    enum AdvEventOp {
        kAdvOpIdle = 0,
        kAdvOpFrame1DirectHit = 1,
        kAdvOpProjectileHit = 2,
        kAdvOpShieldHit = 3,
        kAdvOpMultiHitFollowup = 4,
        kAdvOpTradeBothHit = 5,
        kAdvOpSlideOff = 6,
        kAdvOpGrabThrow = 7,
        kAdvOpAttackerAct = 8,
        kAdvOpDefenderAct = 9,
        kAdvOpBothAct = 10,
        kAdvOpBusyTick = 11,
        kAdvOpKoRespawn = 12,
        kAdvOpResetMidExchange = 13,
        kAdvOpRemoveDefender = 14,
        kAdvOpCount = 15
    };

    struct AdvStepSpec {
        u8 op;
        u8 swapRoles; // 0: P1->P2, 1: P2->P1
        s16 hitlag;
        s16 hitstun;
        s16 shieldStun;
        u8 tolerance;
    };

    struct AdvSinkLog {
        enum { kCap = 128 };
        int count;
        game::Advantage items[kCap];
    };
    static AdvSinkLog s_advLog;

    static void fuzzAdvSink(const game::Advantage& r)
    {
        if (s_advLog.count < AdvSinkLog::kCap)
        {
            s_advLog.items[s_advLog.count] = r;
        }
        s_advLog.count++;
    }

    struct AdvTracePred {
        u32 failStep;
        char reason[192];
        int emittedCount;
        int shieldEmits;
        int hitEmits;
        int multiHitEmits;
        u32 hash;

        bool operator()(const AdvStepSpec* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            emittedCount = 0;
            shieldEmits = 0;
            hitEmits = 0;
            multiHitEmits = 0;
            hash = 0x811C9DC5u;
            memset(&s_advLog, 0, sizeof(s_advLog));

            setupFuzzTrackerWorld();
            game::fuzz_advantageAttach();
            game::fuzz_advantageReset(fuzzAdvSink);
            game::fuzz_advantageSetTolerance(1);

            FuzzFighterUnit p1 = spawnFighterUnit(0, 0, 0x10000, 201, 10);
            FuzzFighterUnit p2 = spawnFighterUnit(1, 1, 0x20001, 202, 11);
            FuzzFighterUnit* fighters[2] = {&p1, &p2};

            // Start both fighters in Wait.
            for (int i = 0; i < 2; i++)
            {
                fighters[i]->ff->status = game::kStatusWait;
                fighters[i]->ff->statusModule->m_groups = 0x001feu;
            }
            game::trackerStep(true);
            game::trackerStepRuns(true);
            game::trackerHandOver();
            game::fuzz_advantageFrame();

            int seenEmit = 0;
            bool failed = false;
            int curTol = 1;

            for (int step = 0; step < len && !failed; step++)
            {
                const AdvStepSpec& sp = seq[step];
                int attIdx = sp.swapRoles ? 1 : 0;
                int defIdx = 1 - attIdx;
                FuzzFighterUnit& att = *fighters[attIdx];
                FuzzFighterUnit& def = *fighters[defIdx];

                if (sp.op == kAdvOpResetMidExchange)
                {
                    game::fuzz_advantageReset(fuzzAdvSink);
                    if (game::fuzz_lastAdvantage() != NULL)
                    {
                        snprintf(reason, sizeof(reason), "lastAdvantage non-NULL right after advantageReset");
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    curTol = static_cast<int>(sp.tolerance);
                    game::fuzz_advantageSetTolerance(curTol);
                    continue;
                }

                if (sp.op == kAdvOpRemoveDefender && def.alive)
                {
                    g_ftManager->notifyRemoveEntry(def.entryId);
                    soEventSystem::getInstance()->removeManager(def.manageId);
                    g_ftEntryManager->setSlot(def.slotIdx, NULL);
                    def.alive = false;
                }

                if (!p1.alive || !p2.alive)
                {
                    // Still advance tracker + advantage to ensure no phantom emit with missing fighter.
                    game::trackerStep(true);
                    game::trackerStepRuns(true);
                    game::trackerHandOver();
                    game::fuzz_advantageFrame();
                    if (s_advLog.count != seenEmit)
                    {
                        snprintf(reason, sizeof(reason), "phantom advantage emitted while fighter removed");
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    continue;
                }

                game::trackerStep(true);
                game::trackerStepRuns(true);

                // Default: clear per-frame attackActive, decrement hitlag/stun.
                for (int i = 0; i < 2; i++)
                {
                    FuzzFighterUnit& f = *fighters[i];
                    static_cast<soCollisionAttackModuleImpl*>(f.ff->modules->m_collisionAttackModule)->m_isInflict = 0;
                    if (f.ff->stop->m_hitStopRealFrame > 0)
                    {
                        f.ff->stop->m_hitStopRealFrame--;
                    }
                    if (f.ff->hitstun > 0)
                    {
                        f.ff->hitstun--;
                    }
                    if (f.ff->shieldStun > 0)
                    {
                        f.ff->shieldStun--;
                    }
                }

                switch (sp.op)
                {
                case kAdvOpIdle:
                    break;
                case kAdvOpFrame1DirectHit:
                    // Frame-1 direct hit (e.g. Shine): Wait -> SpecialLw (intra-frame actionable=1!), attackActive=1.
                    fireUnitStatus(att, game::kStatusWait, game::kStatusSpecialLw, Situation_Ground);
                    att.ff->statusModule->m_groups = 0u;
                    att.ff->stop->m_hitStopRealFrame = sp.hitlag;
                    static_cast<soCollisionAttackModuleImpl*>(att.ff->modules->m_collisionAttackModule)->m_isInflict =
                        1;

                    fireUnitStatus(def, def.ff->status, game::kStatusDamageAir, Situation_Air);
                    def.ff->hitstun = sp.hitstun > 0 ? sp.hitstun : 14;
                    def.ff->stop->m_hitStopRealFrame = sp.hitlag;
                    def.ff->statusModule->m_groups = 0u;
                    break;
                case kAdvOpProjectileHit:
                    // Non-direct hit (kByElimination): attacker idle with 0 hitlag vs busy.
                    att.ff->status = game::kStatusWait;
                    att.ff->statusModule->m_groups = 0x001feu;
                    att.ff->stop->m_hitStopRealFrame = (sp.hitlag & 1) ? 0 : sp.hitlag;

                    fireUnitStatus(def, def.ff->status, game::kStatusDamage, Situation_Ground);
                    def.ff->hitstun = sp.hitstun > 0 ? sp.hitstun : 10;
                    def.ff->stop->m_hitStopRealFrame = sp.hitlag;
                    def.ff->statusModule->m_groups = 0u;
                    break;
                case kAdvOpShieldHit:
                    fireUnitStatus(att, att.ff->status, game::kStatusAttackAir, Situation_Air);
                    att.ff->statusModule->m_groups = 0u;
                    att.ff->stop->m_hitStopRealFrame = sp.hitlag;
                    static_cast<soCollisionAttackModuleImpl*>(att.ff->modules->m_collisionAttackModule)->m_isInflict =
                        1;

                    fireUnitStatus(def, game::kStatusGuard, game::kStatusGuardDamage, Situation_Ground);
                    def.ff->shieldStun = sp.shieldStun > 0 ? sp.shieldStun : 8;
                    def.ff->stop->m_hitStopRealFrame = sp.hitlag;
                    def.ff->statusModule->m_groups = 0u;
                    break;
                case kAdvOpMultiHitFollowup:
                    att.ff->status = game::kStatusAttackAir;
                    att.ff->statusModule->m_groups = 0u;
                    att.ff->stop->m_hitStopRealFrame = sp.hitlag;
                    static_cast<soCollisionAttackModuleImpl*>(att.ff->modules->m_collisionAttackModule)->m_isInflict =
                        1;

                    fireUnitStatus(def, game::kStatusDamageAir, game::kStatusDamageAir, Situation_Air);
                    def.ff->hitstun = sp.hitstun > 0 ? sp.hitstun : 12;
                    def.ff->stop->m_hitStopRealFrame = sp.hitlag;
                    def.ff->statusModule->m_groups = 0u;
                    break;
                case kAdvOpTradeBothHit:
                    for (int i = 0; i < 2; i++)
                    {
                        FuzzFighterUnit& f = *fighters[i];
                        static_cast<soCollisionAttackModuleImpl*>(f.ff->modules->m_collisionAttackModule)->m_isInflict =
                            1;
                        fireUnitStatus(f, f.ff->status, game::kStatusDamageAir, Situation_Air);
                        f.ff->hitstun = sp.hitstun > 0 ? sp.hitstun : 11;
                        f.ff->stop->m_hitStopRealFrame = sp.hitlag;
                        f.ff->statusModule->m_groups = 0u;
                    }
                    break;
                case kAdvOpSlideOff:
                    // Platform slide-off: Damage (0x43) -> DamageAir (0x44) with non-increasing lag/stun.
                    def.ff->stop->m_hitStopRealFrame = 0;
                    if (def.ff->hitstun > 1)
                    {
                        def.ff->hitstun--;
                    }
                    fireUnitStatus(def, game::kStatusDamage, game::kStatusDamageAir, Situation_Air);
                    def.ff->statusModule->m_groups = 0u;
                    break;
                case kAdvOpGrabThrow:
                    fireUnitStatus(att, game::kStatusCatchPull, game::kStatusThrow, Situation_Ground);
                    att.ff->statusModule->m_groups = 0u;
                    static_cast<soCollisionAttackModuleImpl*>(att.ff->modules->m_collisionAttackModule)->m_isInflict =
                        1;
                    fireUnitStatus(def, game::kStatusCapturePulled, game::kStatusDamageFly, Situation_Air);
                    def.ff->hitstun = sp.hitstun > 0 ? sp.hitstun : 16;
                    def.ff->statusModule->m_groups = 0u;
                    break;
                case kAdvOpAttackerAct:
                    att.ff->stop->m_hitStopRealFrame = 0;
                    att.ff->hitstun = 0;
                    att.ff->shieldStun = 0;
                    fireUnitStatus(att, att.ff->status, game::kStatusWait, Situation_Ground);
                    att.ff->statusModule->m_groups = 0x001feu;
                    break;
                case kAdvOpDefenderAct:
                    def.ff->stop->m_hitStopRealFrame = 0;
                    def.ff->hitstun = 0;
                    def.ff->shieldStun = 0;
                    fireUnitStatus(def, def.ff->status, game::kStatusWait, Situation_Ground);
                    def.ff->statusModule->m_groups = 0x001feu;
                    break;
                case kAdvOpBothAct:
                    for (int i = 0; i < 2; i++)
                    {
                        FuzzFighterUnit& f = *fighters[i];
                        f.ff->stop->m_hitStopRealFrame = 0;
                        f.ff->hitstun = 0;
                        f.ff->shieldStun = 0;
                        fireUnitStatus(f, f.ff->status, game::kStatusWait, Situation_Ground);
                        f.ff->statusModule->m_groups = 0x001feu;
                    }
                    break;
                case kAdvOpBusyTick:
                    for (int i = 0; i < 2; i++)
                    {
                        FuzzFighterUnit& f = *fighters[i];
                        if (f.ff->status == game::kStatusWait)
                        {
                            f.ff->status = game::kStatusLanding;
                        }
                        f.ff->statusModule->m_groups = 0u;
                    }
                    break;
                case kAdvOpKoRespawn:
                    fireUnitStatus(def, def.ff->status, game::kStatusDead, Situation_Air);
                    def.ff->hitstun = 0;
                    def.ff->shieldStun = 0;
                    def.ff->stop->m_hitStopRealFrame = 0;
                    def.ff->statusModule->m_groups = 0u;
                    break;
                default:
                    break;
                }

                game::trackerHandOver();
                game::fuzz_advantageFrame();

                // Validate every newly emitted Advantage record.
                while (seenEmit < s_advLog.count && seenEmit < AdvSinkLog::kCap)
                {
                    const game::Advantage& r = s_advLog.items[seenEmit++];
                    if (r.shield != 0)
                    {
                        shieldEmits++;
                    }
                    else
                    {
                        hitEmits++;
                    }
                    if (r.hits > 1)
                    {
                        multiHitEmits++;
                    }
                    hash ^= static_cast<u32>(r.value & 0xFFFF);
                    hash *= 16777619u;
                    hash ^= static_cast<u32>(r.hits) | (static_cast<u32>(r.shield) << 8);
                    hash *= 16777619u;

                    if (r.attacker < 0 || r.attacker >= game::kMaxTracked || r.defender < 0
                        || r.defender >= game::kMaxTracked || r.attacker == r.defender)
                    {
                        snprintf(reason, sizeof(reason), "bad attacker=%d defender=%d", static_cast<int>(r.attacker),
                                 static_cast<int>(r.defender));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (r.hits < 1)
                    {
                        snprintf(reason, sizeof(reason), "emitted advantage with hits=%u",
                                 static_cast<unsigned>(r.hits));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (r.defenderFrame <= r.hitFrame)
                    {
                        snprintf(reason, sizeof(reason), "defenderFrame=%d <= hitFrame=%d",
                                 static_cast<int>(r.defenderFrame), static_cast<int>(r.hitFrame));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (r.attackerFrame < r.hitFrame)
                    {
                        snprintf(reason, sizeof(reason), "attackerFrame=%d < hitFrame=%d",
                                 static_cast<int>(r.attackerFrame), static_cast<int>(r.hitFrame));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (r.how == game::kByInflict && r.attackerFrame == r.hitFrame)
                    {
                        snprintf(reason, sizeof(reason),
                                 "frame-1 direct hit (kByInflict) latched attacker on hitFrame=%d",
                                 static_cast<int>(r.hitFrame));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    if (r.value != static_cast<s16>(r.defenderFrame - r.attackerFrame))
                    {
                        snprintf(reason, sizeof(reason), "value=%d != def(%d)-att(%d)", static_cast<int>(r.value),
                                 static_cast<int>(r.defenderFrame), static_cast<int>(r.attackerFrame));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    int maxAbs = 180 + curTol + 2;
                    if (r.value < -maxAbs || r.value > maxAbs)
                    {
                        snprintf(reason, sizeof(reason), "advantage %d out of bounds +/-%d", static_cast<int>(r.value),
                                 maxAbs);
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                    u8 expHidden = (r.value > -50 && r.value < 50) ? 0 : 1;
                    if (r.hidden != expHidden)
                    {
                        snprintf(reason, sizeof(reason), "value=%d hidden=%u != expected %u", static_cast<int>(r.value),
                                 static_cast<unsigned>(r.hidden), static_cast<unsigned>(expHidden));
                        failStep = static_cast<u32>(step);
                        failed = true;
                        break;
                    }
                }
            }

            emittedCount = s_advLog.count;
            game::fuzz_advantageDetach();
            game::trackerDetach();
            return failed;
        }
    };

    // ---- 3. Timing Meter Core stateful fuzz step & predicate ----

    struct TimingFuzzPred {
        u32 failStep;
        char reason[192];
        extra::TimingSlotState finalState;

        bool operator()(const extra::TimingStepInput* seq, int len)
        {
            failStep = 0;
            reason[0] = '\0';
            extra::TimingSlotState st;
            extra::tbResetSlot(st);

            for (int i = 0; i < len; i++)
            {
                const extra::TimingStepInput& in = seq[i];
                u32 prevEvents = st.eventCount;
                extra::tbStepSlot(st, in);
                const extra::TimingBarView& v = st.view;

                if (in.mode != extra::kTbModeLCancel && in.mode != extra::kTbModeWavedash)
                {
                    if (v.phase != extra::kTbPhaseHidden || st.holdFrames != 0)
                    {
                        snprintf(reason, sizeof(reason), "mode %u not hidden (phase=%u hold=%u)",
                                 static_cast<unsigned>(in.mode), static_cast<unsigned>(v.phase),
                                 static_cast<unsigned>(st.holdFrames));
                        failStep = static_cast<u32>(i);
                        return true;
                    }
                    continue;
                }

                if (v.phase > extra::kTbPhaseHold || v.kind > extra::kTbKindWavedash || v.outcome > extra::kTbOutcomeMiss)
                {
                    snprintf(reason, sizeof(reason), "view enum OOB phase=%u kind=%u out=%u",
                             static_cast<unsigned>(v.phase), static_cast<unsigned>(v.kind),
                             static_cast<unsigned>(v.outcome));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (!isFiniteFloat(v.ratio) || v.ratio < 0.0f || v.ratio > 1.0f)
                {
                    snprintf(reason, sizeof(reason), "ratio out of [0,1] or non-finite: %.6g",
                             static_cast<double>(v.ratio));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (!isFiniteFloat(v.zoneStart) || v.zoneStart < 0.0f || v.zoneStart > 1.0f || !isFiniteFloat(v.zoneEnd)
                    || v.zoneEnd < 0.0f || v.zoneEnd > 1.0f || (v.hasZone != 0 && v.zoneStart > v.zoneEnd))
                {
                    snprintf(reason, sizeof(reason), "zone invalid [%.4g, %.4g] hasZone=%u",
                             static_cast<double>(v.zoneStart), static_cast<double>(v.zoneEnd),
                             static_cast<unsigned>(v.hasZone));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (st.holdFrames > extra::kTbHoldFrames || v.holdLeft > extra::kTbHoldFrames)
                {
                    snprintf(reason, sizeof(reason), "holdFrames=%u holdLeft=%u > %d",
                             static_cast<unsigned>(st.holdFrames), static_cast<unsigned>(v.holdLeft),
                             static_cast<int>(extra::kTbHoldFrames));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (st.wdPhase > 3)
                {
                    snprintf(reason, sizeof(reason), "wdPhase=%u > 3", static_cast<unsigned>(st.wdPhase));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (st.eventCount < prevEvents)
                {
                    snprintf(reason, sizeof(reason), "eventCount regressed %u < %u", st.eventCount, prevEvents);
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (st.lCancelHits + st.wavedashHits + st.actOutFlashes > st.eventCount)
                {
                    snprintf(reason, sizeof(reason), "hit sum %u > eventCount %u",
                             st.lCancelHits + st.wavedashHits + st.actOutFlashes, st.eventCount);
                    failStep = static_cast<u32>(i);
                    return true;
                }
                if (!isFiniteFloat(st.holdRatio) || st.holdRatio < 0.0f || st.holdRatio > 1.0f)
                {
                    snprintf(reason, sizeof(reason), "holdRatio invalid: %.6g", static_cast<double>(st.holdRatio));
                    failStep = static_cast<u32>(i);
                    return true;
                }
                u32 faded = extra::tbFadeAlpha(v.fillColor, st.holdFrames, st.holdMax);
                if ((faded & 0xFFFFFF00u) != (v.fillColor & 0xFFFFFF00u)
                    || (faded & 0xFFu) > (v.fillColor & 0xFFu))
                {
                    snprintf(reason, sizeof(reason), "tbFadeAlpha corrupted color %08x -> %08x", v.fillColor, faded);
                    failStep = static_cast<u32>(i);
                    return true;
                }
            }
            finalState = st;
            return false;
        }
    };

    // Synthetic predicate for shrinkSequence self-test.
    struct OrderedTripleBug {
        int a, b, c;
        bool operator()(const int* seq, int len) const
        {
            int state = 0;
            for (int i = 0; i < len; i++)
            {
                if (state == 0 && seq[i] == a)
                {
                    state = 1;
                }
                else if (state == 1 && seq[i] == b)
                {
                    state = 2;
                }
                else if (state == 2 && seq[i] == c)
                {
                    return true;
                }
            }
            return false;
        }
    };
}

TEST(fuzz_trackers, shrink_sequence_minimizes_failing_trace_deterministically)
{
    FuzzRng rng(0x544D5348u);
    for (int trial = 0; trial < 30; trial++)
    {
        int seq[96];
        for (int i = 0; i < 96; i++)
        {
            seq[i] = rng.intRange(1, 50);
        }
        int p0 = rng.intRange(0, 30);
        int p1 = rng.intRange(p0 + 1, 62);
        int p2 = rng.intRange(p1 + 1, 95);
        seq[p0] = 777;
        seq[p1] = 888;
        seq[p2] = 999;

        int copy[96];
        memcpy(copy, seq, sizeof(seq));

        OrderedTripleBug pred = {777, 888, 999};
        int n1 = shrinkSequence(seq, 96, pred);
        int n2 = shrinkSequence(copy, 96, pred);

        CHECK_EQ(3, n1);
        CHECK_EQ(n1, n2);
        CHECK_EQ(0, memcmp(seq, copy, sizeof(int) * 3));
        CHECK_EQ(777, seq[0]);
        CHECK_EQ(888, seq[1]);
        CHECK_EQ(999, seq[2]);
        CHECK(pred(seq, n1));
    }
    NOTE("30 trials shrunk 96-step noise traces to exact 3-step reproducer");
}

TEST(fuzz_trackers, tracker_bursts_floorhug_hitstun_swaps_and_replay)
{
    // 1. Exhaustive sweep of hitstunStatus / effectiveHitstun & overlayIasaActive.
    static const int kRawVals[] = {-32768, -100, -1, 0, 1, 7, 14, 120, 32767};
    for (int st = -16; st <= 0x200; st++)
    {
        bool hsSt = game::hitstunStatus(st);
        bool expectedHs = (st >= game::kStatusDamage && st < game::kStatusDamageFall) || st == game::kStatusDownDamage
                          || st == game::kStatusDownReflectLr;
        CHECK_EQ(expectedHs, hsSt);
        for (u32 r = 0; r < sizeof(kRawVals) / sizeof(kRawVals[0]); r++)
        {
            s16 eff = game::effectiveHitstun(st, kRawVals[r]);
            if (hsSt && kRawVals[r] > 0)
            {
                CHECK_EQ(static_cast<int>(kRawVals[r]), static_cast<int>(eff));
            }
            else
            {
                CHECK_EQ(0, static_cast<int>(eff));
            }
        }
    }

    FuzzRng ovRng(0x74726B01u);
    for (int i = 0; i < 400; i++)
    {
        game::FighterFrame ff;
        memset(&ff, 0, sizeof(ff));
        ff.status = ovRng.pickInterestingStatus();
        ff.airborne = ovRng.coin(50u) ? 1 : 0;
        ff.hitlag = static_cast<s16>(ovRng.intRange(0, 10));
        ff.hitstun = static_cast<s16>(ovRng.intRange(0, 10));
        ff.cancel = ovRng.coin(40u) ? 1 : 0;
        ff.groups = ovRng.next();
        ff.actionable = ovRng.coin(50u) ? 1 : 0;
        bool iasa = game::overlayIasaActive(ff);
        if (ff.hitlag > 0 || ff.hitstun > 0 || ff.status == game::kStatusGuardDamage)
        {
            CHECK(!iasa);
        }
    }

    // 2. Seeded stateful fuzzing of real tracker.cpp across 48 seeds x 60 steps.
    const int kSeeds = 48;
    const int kSteps = 60;
    int totalFrames = 0;

    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0x74720000u + static_cast<u32>(s) * 0x9E37u;
        FuzzRng rng(seed);
        TrackerStepSpec trace[kSteps];
        memset(trace, 0, sizeof(trace));

        for (int i = 0; i < kSteps; i++)
        {
            TrackerStepSpec& sp = trace[i];
            u32 roll = rng.u32Range(0u, 99u);
            if (roll < 28u)
            {
                sp.op = kTrkOpBurst;
            }
            else if (roll < 48u)
            {
                sp.op = kTrkOpFloorhug;
            }
            else if (roll < 55u)
            {
                sp.op = kTrkOpSuspendResumeKeep;
            }
            else if (roll < 61u)
            {
                sp.op = kTrkOpSuspendResumeForget;
            }
            else if (roll < 67u)
            {
                sp.op = kTrkOpPauseToggle;
            }
            else if (roll < 71u)
            {
                sp.op = kTrkOpCleanRemoveP3;
            }
            else if (roll < 75u)
            {
                sp.op = kTrkOpAbruptDropP3;
            }
            else if (roll < 80u)
            {
                sp.op = kTrkOpTransformSwapP2;
            }
            else
            {
                sp.op = kTrkOpNormal;
            }

            sp.padOnlyHandover = rng.coin(25u) ? 1 : 0;
            for (int f = 0; f < 2; f++)
            {
                sp.burstCount[f] = static_cast<u8>(rng.u32Range(0u, 11u));
                for (int b = 0; b < 12; b++)
                {
                    sp.burstSt[f][b] = rng.pickInterestingStatus();
                }
                sp.endStatus[f] = rng.pickInterestingStatus();
                sp.endAir[f] = rng.coin(50u) ? 1 : 0;
                sp.hitlag[f] = static_cast<s16>(rng.coin(15u) ? rng.intRange(-20, 0) : rng.intRange(0, 25));
                sp.rawHitstun[f] = static_cast<s16>(rng.coin(20u) ? rng.intRange(-15, 0) : rng.intRange(0, 60));
                sp.shieldStun[f] = static_cast<s16>(rng.intRange(-5, 30));
                sp.groups[f] = rng.coin(40u) ? (rng.coin(50u) ? 0x001feu : 0x7ce00u) : (rng.next() & 0xFFFFFu);
                sp.attackActive[f] = rng.coin(35u) ? 1 : 0;
                sp.animCmdKind[f] = static_cast<u8>(rng.u32Range(0u, 5u));
            }
        }

        TrackerTracePred pred;
        if (pred(trace, kSteps))
        {
            int shrunk = shrinkSequence(trace, kSteps, pred);
            pred(trace, shrunk);
            host::test::fail(__FILE__, __LINE__,
                             "tracker fuzz failed seed=0x%08x (len %d -> shrunk %d, step %u): %s "
                             "[first op=%u st0=0x%x st1=0x%x]",
                             seed, kSteps, shrunk, pred.failStep, pred.reason, static_cast<unsigned>(trace[0].op),
                             static_cast<int>(trace[0].endStatus[0]), static_cast<int>(trace[0].endStatus[1]));
            break;
        }
        totalFrames += kSteps;

        if ((s & 7) == 0)
        {
            TrackerTracePred replay;
            CHECK(!replay(trace, kSteps));
            CHECK_EQ(0, memcmp(pred.finalSnap, replay.finalSnap, sizeof(pred.finalSnap)));
        }
    }
    NOTE("%d seeds x %d frames (%d tracker steps)", kSeeds, kSteps, totalFrames);
}

TEST(fuzz_advantage, exchanges_frame1_multihit_shield_trade_slideoff_ko_reset)
{
    // 1. Direct property tests for advantageAttackerCanLatch & advantageIsSlideOff.
    FuzzRng prng(0xAD7A0001u);
    for (int i = 0; i < 600; i++)
    {
        s32 hitF = prng.intRange(0, 5000);
        s32 now = hitF + prng.intRange(0, 4);
        u8 how = static_cast<u8>(prng.u32Range(0u, 2u));
        game::FighterFrame att;
        memset(&att, 0, sizeof(att));
        att.actionable = prng.coin(60u) ? 1 : 0;
        att.hitlag = static_cast<s16>(prng.intRange(0, 8));

        bool got = game::advantageAttackerCanLatch(now, hitF, how, att);
        if (!att.actionable)
        {
            CHECK(!got);
        }
        else if (now == hitF && how == game::kByInflict)
        {
            CHECK(!got);
        }
        else if (now == hitF && att.hitlag > 0)
        {
            CHECK(!got);
        }
        else if (now > hitF)
        {
            CHECK(got);
        }

        game::Tracked def;
        memset(&def, 0, sizeof(def));
        def.cur.shieldReceived = prng.coin(20u) ? 1 : 0;
        def.prev.hitlag = static_cast<s16>(prng.intRange(0, 10));
        def.cur.hitlag = static_cast<s16>(prng.intRange(0, 10));
        def.prev.hitstun = static_cast<s16>(prng.intRange(0, 30));
        def.cur.hitstun = static_cast<s16>(prng.intRange(0, 30));
        def.eventCount = static_cast<u8>(prng.u32Range(0u, 4u));
        bool allSlide = def.eventCount > 0;
        for (int k = 0; k < static_cast<int>(def.eventCount); k++)
        {
            if (prng.coin(75u))
            {
                def.events[k].prev = game::kStatusDamage;
                def.events[k].status = game::kStatusDamageAir;
            }
            else
            {
                def.events[k].prev = prng.pickInterestingStatus();
                def.events[k].status = prng.pickInterestingStatus();
                allSlide = false;
            }
        }
        bool expSlide = !def.cur.shieldReceived && allSlide && def.cur.hitlag <= def.prev.hitlag
                        && def.cur.hitstun <= def.prev.hitstun;
        CHECK_EQ(expSlide, game::advantageIsSlideOff(def));
    }

    // 2. Seeded stateful exchange fuzzer across 60 seeds x 72 frames.
    const int kSeeds = 60;
    const int kSteps = 72;
    int totalEmits = 0;
    int totalShield = 0;
    int totalHit = 0;
    int totalMulti = 0;

    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0xAD7A1000u + static_cast<u32>(s) * 0x517Cu;
        FuzzRng rng(seed);
        AdvStepSpec trace[kSteps];
        memset(trace, 0, sizeof(trace));

        for (int i = 0; i < kSteps; i++)
        {
            AdvStepSpec& sp = trace[i];
            sp.op = static_cast<u8>(rng.u32Range(0u, static_cast<u32>(kAdvOpCount - 1)));
            if (sp.op == kAdvOpRemoveDefender && rng.coin(85u))
            {
                sp.op = kAdvOpShieldHit;
            }
            sp.swapRoles = rng.coin(50u) ? 1 : 0;
            sp.hitlag = static_cast<s16>(rng.intRange(0, 8));
            sp.hitstun = static_cast<s16>(rng.intRange(1, 25));
            sp.shieldStun = static_cast<s16>(rng.intRange(1, 16));
            sp.tolerance = static_cast<u8>(rng.u32Range(0u, 4u));
        }

        AdvTracePred pred;
        if (pred(trace, kSteps))
        {
            int shrunk = shrinkSequence(trace, kSteps, pred);
            pred(trace, shrunk);
            host::test::fail(__FILE__, __LINE__,
                             "advantage fuzz failed seed=0x%08x (len %d -> shrunk %d, step %u): %s [first op=%u]",
                             seed, kSteps, shrunk, pred.failStep, pred.reason, static_cast<unsigned>(trace[0].op));
            break;
        }
        totalEmits += pred.emittedCount;
        totalShield += pred.shieldEmits;
        totalHit += pred.hitEmits;
        totalMulti += pred.multiHitEmits;

        if ((s & 7) == 0)
        {
            AdvTracePred replay;
            CHECK(!replay(trace, kSteps));
            CHECK_EQ(pred.emittedCount, replay.emittedCount);
            CHECK_EQ(pred.hash, replay.hash);
        }
    }
    CHECK(totalEmits > 40);
    CHECK(totalShield > 0);
    CHECK(totalHit > 0);
    CHECK(totalMulti > 0);

    // 3. Dedicated platform slide-off preservation & give-up timeout (> 180 frames) checks.
    {
        AdvStepSpec slideTrace[16];
        memset(slideTrace, 0, sizeof(slideTrace));
        slideTrace[0].op = kAdvOpFrame1DirectHit;
        slideTrace[0].hitlag = 3;
        slideTrace[0].hitstun = 14;
        slideTrace[1].op = kAdvOpBusyTick;
        slideTrace[2].op = kAdvOpSlideOff;
        slideTrace[3].op = kAdvOpAttackerAct;
        slideTrace[4].op = kAdvOpBusyTick;
        slideTrace[5].op = kAdvOpDefenderAct;
        slideTrace[6].op = kAdvOpBothAct;
        slideTrace[7].op = kAdvOpBothAct;
        AdvTracePred pred;
        CHECK(!pred(slideTrace, 8));
        CHECK_EQ(1, pred.emittedCount);
        CHECK_EQ(1, static_cast<int>(s_advLog.items[0].hits));
    }
    {
        AdvStepSpec timeoutTrace[200];
        memset(timeoutTrace, 0, sizeof(timeoutTrace));
        timeoutTrace[0].op = kAdvOpFrame1DirectHit;
        timeoutTrace[0].hitlag = 4;
        timeoutTrace[0].hitstun = 200;
        for (int i = 1; i < 195; i++)
        {
            timeoutTrace[i].op = kAdvOpBusyTick;
        }
        timeoutTrace[195].op = kAdvOpBothAct;
        timeoutTrace[196].op = kAdvOpBothAct;
        timeoutTrace[197].op = kAdvOpBothAct;
        AdvTracePred pred;
        CHECK(!pred(timeoutTrace, 198));
        CHECK_EQ(0, pred.emittedCount);
    }

    NOTE("%d seeds x %d frames, %d exchanges (hit=%d shield=%d multi=%d)", kSeeds, kSteps, totalEmits, totalHit,
         totalShield, totalMulti);
}

TEST(fuzz_timing_meter, adversarial_frames_platform_wavelands_nans_and_bar_bounds)
{
    const int kSeeds = 80;
    const int kSteps = 128;
    int totalFrames = 0;

    for (int s = 0; s < kSeeds; s++)
    {
        u32 seed = 0x746D0000u + static_cast<u32>(s) * 0x7F4Au;
        FuzzRng rng(seed);
        extra::TimingStepInput trace[kSteps];
        memset(trace, 0, sizeof(trace));

        s32 frame = rng.coin(25u) ? rng.intRange(-500, 0) : rng.intRange(0, 50000);
        s16 prevStatus = game::kStatusWait;

        for (int i = 0; i < kSteps; i++)
        {
            extra::TimingStepInput& in = trace[i];
            if (rng.coin(5u))
            {
                frame = rng.coin(50u) ? 0 : rng.intRange(-1000, 1000000);
            }
            else
            {
                frame += rng.coin(10u) ? 0 : 1;
            }
            in.frame = frame;
            in.prevStatus = prevStatus;
            in.status = rng.pickInterestingStatus();
            in.hitlag = static_cast<s16>(rng.intRange(-5, 16));
            in.hitstun = static_cast<s16>(rng.coin(80u) ? 0 : rng.intRange(-2, 30));
            in.posY = rng.adversarialFloat(true); // includes NaN, +Inf, -Inf, +/-1e30f
            in.actIn = static_cast<s16>(rng.coin(40u) ? rng.intRange(0, 30) : rng.intRange(-5, 120));
            in.jumpSquatLen = static_cast<s16>(rng.intRange(-5, 24));
            in.lCancelCounter = rng.intRange(-20, 15);
            in.autoLCancel = rng.coin(20u) ? 1 : 0;
            in.mode = rng.coin(90u) ? static_cast<u8>(rng.u32Range(0u, 4u)) : static_cast<u8>(rng.u32Range(5u, 255u));

            u32 motif = rng.u32Range(0u, 99u);
            if (motif < 15u)
            {
                in.eventCount = 2;
                in.events[0].status = game::kStatusAttackAir;
                in.events[0].prev = prevStatus;
                in.events[0].lCancel = static_cast<s16>(rng.intRange(-10, 8));
                in.events[1].status = game::kStatusLandingAttackAir;
                in.events[1].prev = game::kStatusAttackAir;
                in.events[1].lCancel = static_cast<s16>(rng.intRange(-10, 8));
                in.status = game::kStatusLandingAttackAir;
            }
            else if (motif < 30u)
            {
                in.eventCount = 4;
                in.events[0].status = game::kStatusJumpSquat;
                in.events[0].prev = prevStatus;
                in.events[1].status = game::kStatusJump;
                in.events[1].prev = game::kStatusJumpSquat;
                in.events[2].status = game::kStatusEscapeAir;
                in.events[2].prev = game::kStatusJump;
                in.events[3].status = game::kStatusLandingFallSpecial;
                in.events[3].prev = game::kStatusEscapeAir;
                in.status = game::kStatusLandingFallSpecial;
            }
            else
            {
                in.eventCount = static_cast<u8>(rng.u32Range(0u, 11u));
                int fill = in.eventCount < extra::kTbMaxEvents ? static_cast<int>(in.eventCount) : extra::kTbMaxEvents;
                s16 cur = prevStatus;
                for (int k = 0; k < fill; k++)
                {
                    in.events[k].prev = cur;
                    in.events[k].status = rng.pickInterestingStatus();
                    in.events[k].lCancel = static_cast<s16>(rng.intRange(-25, 15));
                    cur = in.events[k].status;
                }
            }
            prevStatus = in.status;
        }

        TimingFuzzPred pred;
        if (pred(trace, kSteps))
        {
            int shrunk = shrinkSequence(trace, kSteps, pred);
            pred(trace, shrunk);
            host::test::fail(__FILE__, __LINE__,
                             "timing_meter fuzz failed seed=0x%08x (len %d -> shrunk %d, step %u): %s "
                             "[step0 frame=%d mode=%u st=0x%x]",
                             seed, kSteps, shrunk, pred.failStep, pred.reason, static_cast<int>(trace[0].frame),
                             static_cast<unsigned>(trace[0].mode), static_cast<int>(trace[0].status));
            break;
        }
        totalFrames += kSteps;

        extra::TimingSlotState fresh;
        extra::tbResetSlot(fresh);
        extra::TimingSlotState resetCopy = pred.finalState;
        extra::tbResetSlot(resetCopy);
        CHECK_EQ(0, memcmp(&fresh, &resetCopy, sizeof(extra::TimingSlotState)));

        if ((s & 7) == 0)
        {
            TimingFuzzPred replay;
            CHECK(!replay(trace, kSteps));
            CHECK_EQ(0, memcmp(&pred.finalState, &replay.finalState, sizeof(extra::TimingSlotState)));
        }
    }

    // Dedicated elevated platform waveland invariant under extreme Y deltas (incl. NaN/Inf).
    {
        static const float kStartYs[] = {0.0f, -50.0f, 100.0f, 1e6f};
        static const float kEndYs[] = {3.01f, 25.0f, -45.0f, 1e6f + 10.0f, makeNaN(), makeInf(false), makeInf(true)};
        for (u32 a = 0; a < sizeof(kStartYs) / sizeof(kStartYs[0]); a++)
        {
            for (u32 b = 0; b < sizeof(kEndYs) / sizeof(kEndYs[0]); b++)
            {
                float dy = kEndYs[b] - kStartYs[a];
                if (dy == dy && dy > -extra::kTbPlatformDeltaY && dy < extra::kTbPlatformDeltaY)
                {
                    continue;
                }
                extra::TimingSlotState st;
                extra::tbResetSlot(st);
                extra::TimingStepInput in;
                memset(&in, 0, sizeof(in));
                in.mode = extra::kTbModeWavedash;
                in.frame = 100;
                in.posY = kStartYs[a];
                in.status = game::kStatusJumpSquat;
                in.eventCount = 1;
                in.events[0].status = game::kStatusJumpSquat;
                extra::tbStepSlot(st, in);

                in.frame = 104;
                in.status = game::kStatusJump;
                in.eventCount = 1;
                in.events[0].prev = game::kStatusJumpSquat;
                in.events[0].status = game::kStatusJump;
                extra::tbStepSlot(st, in);

                in.frame = 112;
                in.posY = kEndYs[b];
                in.status = game::kStatusLandingFallSpecial;
                in.eventCount = 2;
                in.events[0].prev = game::kStatusJump;
                in.events[0].status = game::kStatusEscapeAir;
                in.events[1].prev = game::kStatusEscapeAir;
                in.events[1].status = game::kStatusLandingFallSpecial;
                extra::tbStepSlot(st, in);

                CHECK_EQ(0u, st.eventCount);
                CHECK_EQ(static_cast<int>(extra::kTbPhaseHidden), static_cast<int>(st.view.phase));
            }
        }
    }

    // Adversarial overhead/wavedash timing bar pointer cell bounds check.
    FuzzRng barRng(0xBA400001u);
    for (int cells = 1; cells <= 64; cells++)
    {
        for (int i = 0; i < 32; i++)
        {
            extra::WdResult r;
            memset(&r, 0, sizeof(r));
            r.kind = static_cast<u8>(barRng.u32Range(0u, 5u));
            r.outcome = static_cast<u8>(barRng.u32Range(0u, 10u));
            r.jumpsquatToDodge = static_cast<s16>(barRng.intRange(-32768, 32767));
            r.airdodgeAirFrames = static_cast<s16>(barRng.intRange(-32768, 32767));
            r.earlyGuardInSquat = static_cast<u8>(barRng.u32Range(0u, 2u));
            r.earlyGuardFrames = static_cast<u8>(barRng.u32Range(0u, 255u));
            int idx = extra::wdTimingBarPointerCell(r, cells);
            CHECK(idx >= -1 && idx < cells);
        }
    }

    NOTE("%d seeds x %d frames (%d timing steps) + 2048 bar checks", kSeeds, kSteps, totalFrames);
}
