#include "extra/stage_options.h"

#include "extra/extra2_bridge.h"

#include <math.h>
#include <string.h>
#include <gf/gf_archive.h>
#include <gf/gf_model.h>
#include <gf/gf_module.h>
#include <gm/gm_global.h>
#include <gr/collision/gr_collision.h>
#include <gr/collision/gr_collision_joint.h>
#include <gr/ground.h>
#include <nw4r/g3d/g3d_resfile.h>
#include <st/st_common_gimmick.h>
#include <st/st_positions.h>
#include <st/st_trigger.h>
#include <st/stage.h>

#include "extra/break_targets.h"
#ifdef TM_MODULE_EXTRA_CHAR
#include "extra/char_training.h"
#endif
#if !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_DRILLS)
#include "extra/drill_hud.h"
#include "extra/drill_practice_driver.h"
#endif
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "extra/stage_options_logic.h"
#include "main/extra.h"
#include "main/settings.h"
#include "main/ui/pages/scenarios.h"
#include "shared/game/mem.h"
#include "shared/pplus_addrs.h"
#include "shared/log.h"
#include "shared/math_util.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kMaxGroundWalk = 64,
            kMaxCollWalk = 64,
            kMaxMovingGrounds = 8,
            // g_grCollisionList (0x8049E57C, sora_melee grCollision update 0x8011269C):
            // +0 count, +4 sentinel LinkListNode; node is at grCollision + 0x30 (48).
            kGrCollisionListAddr = addrs::dol::kGrCollisionList,
            kGrCollisionNodeOffset = 0x30,
            // g_ecMgr (0x805A0148), ecMgr::endEffect(u32) (0x80060C54), and
            // cmRemoveQuake(int) (0x8009DD40, RSBE01.lst).
            kEcMgrPtrAddr = addrs::dol::kEcMgrPtr,
            kEcEndEffectAddr = addrs::dol::kEcEndEffect,
            kCmRemoveQuakeAddr = addrs::dol::kCameraRemoveQuake,
            // g_GameGlobal->m_modeMelee + 0x29 bit 0x20: P+ m_isHazardOff (Random.asm:1024-1031).
            kModeMeleeHazardOffset = 0x29,
            kModeMeleeHazardOffBit = 0x20,
            // Ground + 0x6D bit 0x10: Ground::m_isPauseAnim (Ground::processAnim 0x8096A658).
            kGroundPauseAnimOffset = 0x6D,
            kGroundPauseAnimBit = 0x10,
            // grCollisionJoint + 0x54 bit 0x80: cleared to reset prev=cur vertices
            // and suppress phantom carry velocity on instant teleports (0x8011375C).
            kJointCarryOffset = 0x54,
            kJointCarryBit = 0x80,
            // STDT header magic ("STDT") and payload offset into stDataContainerData (testStageDataInit 0x8092DDB4).
            kStdtMagic = 0x53544454,
            kStdtPayloadOffset = 0x14,
            // grIzumiSpout offsets (st_dxfountain_ht.rel .text + 0x7F8..0x1274).
            kSpoutStateOffset = 0x160,
            kSpoutTimerOffset = 0x164,
            kSpoutCurChrOffset = 0x1A8,
            kSpoutTargetFrameOffset = 0x1B8,
            // grGreenhillBreak (st_greenhill_ht.rel +0xB748) & grVillageAshiba (st_smashville_ht.rel +0x2764).
            kGhzCurAnimOffset = 0x174,
            kSvCurAnimOffset = 0x168,
            // grDxGreensWhispy offsets (st_dreamland64_ht.rel .text + 0xAEA0..0xBB50).
            kWhispySubStateOffset = 0x150,
            kWhispyTimerOffset = 0x154,
            kWhispyEfIdOffset = 0x158,
            kWhispyStateOffset = 0x15C,
            kWhispyAnimWorkOffset = 0x164,
            kWhispyTriggerOffset = 0x16C,
            // Quiet NaN bit pattern for Whispy's cooldown timer (matches STDT[21] -inf - -inf).
            kQuietNaN = 0x7FC00000
        };

        typedef void (*VSetAnim4)(Ground*, u32, u32, u32, u32);
        typedef void (*VSetFrame1)(Ground*, float);
        typedef void (*VWhispyAnim)(Ground*, u32, u32, u32, void*);
        typedef void (*EcEndEffectFn)(void*, u32);
        typedef void (*CmRemoveQuakeFn)(int);

        struct LiveStage {
            Stage* stage;
            int preset;
            bool initialHazardOff;
            bool appliedHazardOff;
            u8 appliedPlatformMode;
            u8 appliedFod[2];
            bool initialized;
            bool forceReapply;

            Ground* spout[2]; // FoD 80, 81
            Ground* whispy;   // Dream Land 2
            Ground* ashiba[2]; // Smashville 80, 81
            Ground* ghzPlat;  // GHZ / Dead Line 80
            Ground* crayonClouds[2]; // Yoshi's Island Brawl 80 (support clouds), 81 (indicator)
            Ground* moving[kMaxMovingGrounds];
            int movingCount;
        };

        static LiveStage* s_live = NULL;

        static bool prefixMatchCI(const char* str, const char* prefix)
        {
            if (str == NULL || prefix == NULL)
            {
                return false;
            }
            while (*prefix != '\0')
            {
                char a = *str++;
                char b = *prefix++;
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
                if (a != b)
                {
                    return false;
                }
            }
            return true;
        }

        // Checks g_gfModuleManager->m_moduleInfos[0..15] for a loaded module
        // whose name starts with `prefix` (gfModuleManager::isLoaded 0x80027300).
        static bool moduleLoadedPrefix(const char* prefix)
        {
            if (!game::isRam(g_gfModuleManager))
            {
                return false;
            }
            const u8* base = reinterpret_cast<const u8*>(g_gfModuleManager) + 8;
            for (int i = 0; i < 16; i++)
            {
                const u8* info = base + i * 60;
                u8 flags = info[25];
                if ((flags & 0x10) == 0)
                {
                    continue;
                }
                const char* name = reinterpret_cast<const char*>(info + 26);
                if (prefixMatchCI(name, prefix))
                {
                    return true;
                }
            }
            return false;
        }

        static bool readGameHazardOff()
        {
            if (!game::isRam(g_GameGlobal) || !game::isRam(g_GameGlobal->m_modeMelee))
            {
                return false;
            }
            const u8* mode = reinterpret_cast<const u8*>(g_GameGlobal->m_modeMelee);
            return (mode[kModeMeleeHazardOffset] & kModeMeleeHazardOffBit) != 0;
        }

        static void writeGameHazardOff(bool off)
        {
            if (!game::isRam(g_GameGlobal) || !game::isRam(g_GameGlobal->m_modeMelee))
            {
                return;
            }
            u8* mode = reinterpret_cast<u8*>(g_GameGlobal->m_modeMelee);
            if (off)
            {
                mode[kModeMeleeHazardOffset] |= kModeMeleeHazardOffBit;
            }
            else
            {
                mode[kModeMeleeHazardOffset] &= static_cast<u8>(~kModeMeleeHazardOffBit);
            }
        }

        static void restoreGlobalHazardOff(LiveStage& live)
        {
            if (shouldRestoreGlobalHazardOff(live.initialized, live.preset, live.initialHazardOff,
                                             live.appliedHazardOff))
            {
                writeGameHazardOff(live.initialHazardOff);
                live.appliedHazardOff = live.initialHazardOff;
            }
        }

        static void* vtableSlot(const void* obj, u32 offset)
        {
            u32 vt = game::wordAt(obj, 0x3C); // gfTask/Ground vtable pointer is at +0x3C
            if (!game::isRamWord(reinterpret_cast<const void*>(vt), offset))
            {
                return NULL;
            }
            u32 fn = game::wordAt(reinterpret_cast<void*>(vt), offset);
            return game::isRam(reinterpret_cast<void*>(fn)) ? reinterpret_cast<void*>(fn) : NULL;
        }

        static u32 groundChrFrameCount(Ground* g)
        {
            if (!game::isRam(g) || g->m_modelAnimNum == 0 || !game::isRam(g->m_modelAnims))
            {
                return 0;
            }
            gfModelAnimation* anim = g->m_modelAnims[0];
            if (!game::isRam(anim) || !game::isRam(anim->m_anmObjChrRes))
            {
                return 0;
            }
            return anim->getFrameCount();
        }

        static bool groundHasChrAnim(Ground* g, u32 minFrames)
        {
            return groundChrFrameCount(g) >= minFrames;
        }

        static bool groundHasNode(Ground* g, const char* nodeName)
        {
            if (!game::isRam(g) || g->m_modelAnimNum == 0 || !game::isRam(g->m_sceneModels))
            {
                return false;
            }
            u32 idx = 0;
            u32 count = g->m_modelAnimNum;
            if (count > 8)
            {
                count = 8;
            }
            for (u32 m = 0; m < count; m++)
            {
                if (game::isRam(g->m_sceneModels[m]) && g->getNodeIndex(&idx, m, nodeName))
                {
                    return true;
                }
            }
            return false;
        }

        static void addMovingGround(LiveStage& live, Ground* g)
        {
            if (!game::isRam(g) || live.movingCount >= kMaxMovingGrounds)
            {
                return;
            }
            for (int i = 0; i < live.movingCount; i++)
            {
                if (live.moving[i] == g)
                {
                    return;
                }
            }
            live.moving[live.movingCount++] = g;
        }

        // Walks g_grCollisionList and invokes `clearCarry` (when target != NULL)
        // or collects animated COLL-bound moving grounds (when target == NULL).
        static void scanCollisionJoints(LiveStage* live, Ground* clearTarget)
        {
            u32 listAddr = kGrCollisionListAddr;
            u32 sentinel = listAddr + 4;
            u32 node = game::wordAt(reinterpret_cast<void*>(sentinel), 0);
            for (int step = 0; step < kMaxCollWalk && node != sentinel && game::isRam(reinterpret_cast<void*>(node));
                 step++)
            {
                grCollision* coll = reinterpret_cast<grCollision*>(node - kGrCollisionNodeOffset);
                if (game::isRam(coll) && coll->m_jointLen > 0 && coll->m_jointLen <= 128
                    && game::isRam(coll->m_joints))
                {
                    for (int j = 0; j < coll->m_jointLen; j++)
                    {
                        grCollisionJoint* joint = &coll->m_joints[j];
                        Ground* owner = joint->m_ground;
                        if (clearTarget != NULL)
                        {
                            if (owner == clearTarget)
                            {
                                u8* flags = reinterpret_cast<u8*>(joint) + kJointCarryOffset;
                                *flags &= static_cast<u8>(~kJointCarryBit);
                            }
                        }
                        else if (live != NULL && game::isRam(owner) && joint->m_nodeIndex != 0xFFFF
                                 && game::isRam(joint->m_matrix) && groundHasChrAnim(owner, 2))
                        {
                            addMovingGround(*live, owner);
                        }
                    }
                }
                node = game::wordAt(reinterpret_cast<void*>(node), 0);
            }
        }

        static void clearCarryVelocity(Ground* g)
        {
            if (game::isRam(g))
            {
                scanCollisionJoints(NULL, g);
            }
        }

        static void setPauseAnim(Ground* g, bool pause)
        {
            if (!game::isRam(g))
            {
                return;
            }
            u8* flags = reinterpret_cast<u8*>(g) + kGroundPauseAnimOffset;
            if (pause)
            {
                *flags |= kGroundPauseAnimBit;
            }
            else
            {
                *flags &= static_cast<u8>(~kGroundPauseAnimBit);
            }
        }

#pragma dont_inline on
        static void jumpGround(Ground* g, float frame, u32 minFrames = 0)
        {
            if (!game::isRam(g) || (minFrames != 0 && !game::isRam(g->m_modelAnims)))
            {
                return;
            }
            setPauseAnim(g, true);
            u32 n = g->m_modelAnimNum;
            if (n > 16)
            {
                n = 16;
            }
            for (u32 i = 0; i < n; i++)
            {
                if (minFrames != 0)
                {
                    gfModelAnimation* anim = g->m_modelAnims[i];
                    if (!game::isRam(anim) || !game::isRam(anim->m_anmObjChrRes) || anim->getFrameCount() < minFrames)
                    {
                        continue;
                    }
                }
                g->setMotionFrame(frame, i);
            }
            clearCarryVelocity(g);
        }

        static void applyPlatformTarget(const LiveStage& live, Ground* g, Ground* aux, float target, u32 trackIdx,
                                        u32 minFrames, u8 platMode, bool force)
        {
            bool hasAux = game::isRam(aux);
            if (target >= 0.0f)
            {
                if (force || live.appliedPlatformMode != platMode
                    || math::absf(g->getMotionFrame(trackIdx) - target) > 0.05f)
                {
                    jumpGround(g, target, minFrames);
                    if (hasAux) jumpGround(aux, target, 0);
                }
                else
                {
                    setPauseAnim(g, true);
                    if (hasAux) setPauseAnim(aux, true);
                }
            }
            else
            {
                bool pause = (platMode == main::kStagePlatFreeze);
                setPauseAnim(g, pause);
                if (hasAux)
                {
                    setPauseAnim(aux, pause);
                    if (force || live.appliedPlatformMode != platMode)
                    {
                        aux->setMotionFrame(g->getMotionFrame(trackIdx), 0);
                    }
                }
            }
        }
#pragma dont_inline reset

        static void* fetchStageStdt(int miscIndex)
        {
            Stage* stage = extraStage();
            if (!game::isRam(stage))
            {
                return NULL;
            }
            stCommonGimmick* st = static_cast<stCommonGimmick*>(stage);
            if (!game::isRam(st->m_fileData))
            {
                return NULL;
            }
            void* raw = st->m_fileData->getData(Data_Type_Misc, miscIndex, 0xFFFE);
            if (!game::isRam(raw) || game::wordAt(raw, 0) != kStdtMagic)
            {
                return NULL;
            }
            return reinterpret_cast<u8*>(raw) + kStdtPayloadOffset;
        }

        // ---- Per-stage apply routines --------------------------------------

        static void applyFodSpout(LiveStage& live, int side, u8 heightChoice, bool hazardOff, bool force)
        {
            Ground* spout = live.spout[side];
            if (!game::isRam(spout))
            {
                return;
            }
            VSetAnim4 setAnim = reinterpret_cast<VSetAnim4>(vtableSlot(spout, 0x1E8));
            VSetFrame1 setFrame = reinterpret_cast<VSetFrame1>(vtableSlot(spout, 0x1E4));
            if (setAnim == NULL || setFrame == NULL)
            {
                return;
            }
            u32* state = reinterpret_cast<u32*>(reinterpret_cast<u8*>(spout) + kSpoutStateOffset);
            float* timer = reinterpret_cast<float*>(reinterpret_cast<u8*>(spout) + kSpoutTimerOffset);
            u32* curChr = reinterpret_cast<u32*>(reinterpret_cast<u8*>(spout) + kSpoutCurChrOffset);
            float* targetFrame = reinterpret_cast<float*>(reinterpret_cast<u8*>(spout) + kSpoutTargetFrameOffset);

            float wantedFrame = fodFrameForChoice(heightChoice);
            if (wantedFrame >= 0.0f)
            {
                bool switchedAnim = false;
                if (*curChr != 2)
                {
                    setAnim(spout, 2, 3, 2, 0);
                    switchedAnim = true;
                }
                *state = 0;
                *targetFrame = wantedFrame;
                setPauseAnim(spout, false);
                float cur = spout->getMotionFrame(0);
                if (force || switchedAnim || live.appliedFod[side] != heightChoice || math::absf(cur - wantedFrame) > 0.05f)
                {
                    setFrame(spout, wantedFrame);
                    clearCarryVelocity(spout);
                }
                live.appliedFod[side] = heightChoice;
                return;
            }

            // Default height: follow active hazard mode.
            bool changedFromOverride = live.appliedFod[side] != main::kFodDefault;
            bool wantChr0 = hazardOff;
            if (wantChr0)
            {
                if (*curChr != 0)
                {
                    setAnim(spout, 0, 0, 0, 0);
                    clearCarryVelocity(spout);
                }
                *state = 0;
                setPauseAnim(spout, false);
            }
            else
            {
                bool switched = false;
                if (*curChr != 2)
                {
                    setAnim(spout, 2, 3, 2, 0);
                    switched = true;
                }
                if (switched || changedFromOverride)
                {
                    float defFrame = side == 0 ? 43.0f : 64.0f;
                    *targetFrame = defFrame;
                    if (switched)
                    {
                        setFrame(spout, defFrame);
                        clearCarryVelocity(spout);
                    }
                    *timer = 60.0f;
                    *state = 1;
                    setPauseAnim(spout, false);
                }
            }
            live.appliedFod[side] = main::kFodDefault;
        }

        static void applyDreamLandPositions(bool hazardOff)
        {
            Stage* stage = extraStage();
            if (!game::isRam(stage) || !game::isRam(stage->m_stagePositions))
            {
                return;
            }
            stCommonGimmick* st = static_cast<stCommonGimmick*>(stage);
            if (!game::isRam(st->m_fileData))
            {
                return;
            }
            void* posData = st->m_fileData->getData(Data_Type_Model, hazardOff ? 180 : 100, 0xFFFE);
            if (!game::isRam(posData))
            {
                return;
            }
            nw4r::g3d::ResFile res(posData);
            stage->m_stagePositions->loadPositionData(&res);
            stage->updateStagePositions();
        }

        static void applyDreamLand(const LiveStage& live, bool hazardOff, u8 platMode, bool hazardChanged, bool force)
        {
            Ground* whispy = live.whispy;
            Stage* stage = extraStage();
            if (!game::isRam(whispy) || !game::isRam(stage))
            {
                return;
            }
            void* desiredStdt = fetchStageStdt(hazardOff ? 21 : 20);
            bool stdtMismatch = desiredStdt != NULL && (stage->m_stageData != desiredStdt || whispy->m_stageData != desiredStdt);
            if (desiredStdt != NULL && stdtMismatch)
            {
                stage->m_stageData = desiredStdt;
                whispy->m_stageData = desiredStdt;
            }

            if (hazardChanged || force || stdtMismatch)
            {
                applyDreamLandPositions(hazardOff);
            }

            u8* wb = reinterpret_cast<u8*>(whispy);
            u32* timerBits = reinterpret_cast<u32*>(wb + kWhispyTimerOffset);
            u8* state = wb + kWhispyStateOffset;
            u8* subState = wb + kWhispySubStateOffset;
            WhispyLockDecision d = resolveWhispyLock(platMode, *state, hazardOff);

            if (d.clearActiveWind)
            {
                stTrigger* trig = *reinterpret_cast<stTrigger**>(wb + kWhispyTriggerOffset);
                if (game::isRam(trig))
                {
                    trig->setAreaSleep(true);
                }
                CmRemoveQuakeFn removeQuake = reinterpret_cast<CmRemoveQuakeFn>(kCmRemoveQuakeAddr);
                removeQuake(1);
                u32* efIdPtr = reinterpret_cast<u32*>(wb + kWhispyEfIdOffset);
                u32 efId = *efIdPtr;
                void* ecMgr = reinterpret_cast<void*>(game::wordAt(reinterpret_cast<void*>(kEcMgrPtrAddr), 0));
                if (efId != 0 && game::isRam(ecMgr))
                {
                    EcEndEffectFn endEf = reinterpret_cast<EcEndEffectFn>(kEcEndEffectAddr);
                    endEf(ecMgr, efId);
                }
                *efIdPtr = 0;
            }
            if (d.forceAbort)
            {
                VWhispyAnim setAnim = reinterpret_cast<VWhispyAnim>(vtableSlot(whispy, 0x1D0));
                if (setAnim != NULL)
                {
                    setAnim(whispy, 0, 0, 1, wb + kWhispyAnimWorkOffset);
                }
                *subState = 0;
                *state = kWhispyStateWait0;
            }
            if (d.holdQuietNaN)
            {
                *timerBits = d.timerBits;
            }
            else if (d.triggerBlow)
            {
                *reinterpret_cast<float*>(wb + kWhispyTimerOffset) = d.timerValue;
                *subState = 0;
                *state = d.targetState;
            }
            else if (d.keepBlowing)
            {
                // Keep Whispy blowing indefinitely while locked to Blow Left / Blow Right.
                *(wb + kWhispyOffBlowLoops) = static_cast<u8>(kWhispyBlowLoopsMin);
            }
            else if (!d.overrideActive)
            {
                // Re-enable natural wind cycle when returning to Normal from HazOff or Off.
                if (hazardChanged || whispyTimerIsNaN(*timerBits))
                {
                    *state = kWhispyStateReseed;
                    *subState = 0;
                }
            }
        }

        static bool swapGroundAnim(Ground* g, u8 wantAnim)
        {
            // m_modelAnimNum is the number of animation track slots (1 on Smashville
            // and Green Hill Zone), not the number of BRRES animation clips (wantAnim 0/1).
            if (!game::isRam(g) || g->m_modelAnimNum == 0u || !game::isRam(g->m_modelAnims))
            {
                return false;
            }
            VSetAnim4 setAnim = reinterpret_cast<VSetAnim4>(vtableSlot(g, 0x1E0));
            if (setAnim == NULL)
            {
                return false;
            }
            setAnim(g, wantAnim, 1, 1, 0);
            return true;
        }

        static void applySmashville(const LiveStage& live, bool hazardOff, u8 platMode, bool force)
        {
            Ground* plat = live.ashiba[0];
            Ground* shadow = live.ashiba[1];
            if (!game::isRam(plat))
            {
                return;
            }
            u8 wantAnim = hazardOff ? 1 : 0;
            bool hasShad = game::isRam(shadow);
            bool needAnimSwap = (*(reinterpret_cast<u8*>(plat) + kSvCurAnimOffset) != wantAnim)
                                || (hasShad && *(reinterpret_cast<u8*>(shadow) + kSvCurAnimOffset) != wantAnim);

            if (needAnimSwap)
            {
                float savedFrame = plat->getMotionFrame(0);
                Ground* gs[2] = {plat, hasShad ? shadow : NULL};
                for (int i = 0; i < 2; i++)
                {
                    if (gs[i] != NULL && swapGroundAnim(gs[i], wantAnim))
                    {
                        gs[i]->setMotionFrame(savedFrame, 0);
                    }
                }
                clearCarryVelocity(plat);
                force = true;
            }
            applyPlatformTarget(live, plat, shadow, platformTargetFrame(kPresetSmashville, platMode, hazardOff), 0, 0,
                                platMode, force);
        }

        static void applyGreenHillOrDeadLine(const LiveStage& live, int preset, bool hazardOff, u8 platMode, bool force)
        {
            Ground* plat = live.ghzPlat;
            if (!game::isRam(plat))
            {
                return;
            }
            u8 wantAnim = hazardOff ? 1 : 0;
            if (*(reinterpret_cast<u8*>(plat) + kGhzCurAnimOffset) != wantAnim && swapGroundAnim(plat, wantAnim))
            {
                clearCarryVelocity(plat);
                force = true;
            }
            applyPlatformTarget(live, plat, NULL, platformTargetFrame(preset, platMode, hazardOff), 0, 0, platMode,
                                force);
        }

        // Yoshi's Island Brawl (st_crayon_noshyguy_ht.rel): ModelData[80] owns the
        // 2880f support clouds / timedGhosts (anims 2..6, COLL[3] joints AKumoAMKasure01/r)
        // and ModelData[81] owns the synced BlarggwichIndicator (anim 0).
        // Under Hazards OFF, stCrayon::createObj omits both grounds and COLL[3], so live
        // Hazards OFF parks both underground at f0, disables collision, and hides them
        // with zero StageInstance allocations.
        static void applyYoshisIsland(const LiveStage& live, bool hazardOff, u8 platMode, bool force)
        {
            Ground* clouds = live.crayonClouds[0];
            Ground* ind = live.crayonClouds[1];
            if (!game::isRam(clouds))
            {
                return;
            }
            u32 trackIdx = clouds->m_modelAnimNum > 3 ? 3 : 0;
            clouds->setVisibility(hazardOff ? 0 : 1);
            clouds->setEnableCollisionStatus(!hazardOff);
            if (game::isRam(ind))
            {
                ind->setVisibility(hazardOff ? 0 : 1);
            }
            float target = hazardOff ? 0.0f : platformTargetFrame(kPresetYoshisIsland, platMode, false);
            applyPlatformTarget(live, clouds, ind, target, trackIdx, 1000,
                                hazardOff ? live.appliedPlatformMode : platMode, force);
        }

        static void applyGenericPlatforms(const LiveStage& live, int preset, u8 platMode, bool hazardOff, bool force)
        {
            float target = platformTargetFrame(preset, platMode, hazardOff);
            for (int i = 0; i < live.movingCount; i++)
            {
                Ground* g = live.moving[i];
                if (game::isRam(g))
                {
                    applyPlatformTarget(live, g, NULL, target, 0, 0, platMode, force);
                }
            }
        }

        // ---- Detection -----------------------------------------------------

        static void detectStage(LiveStage& live)
        {
            memset(&live, 0, sizeof(live));
            Stage* stage = extraStage();
            if (!game::isRam(stage))
            {
                main::setStagePlatformRowPreset(kPresetNone);
                return;
            }
            live.stage = stage;
            live.initialHazardOff = readGameHazardOff();
            live.appliedHazardOff = live.initialHazardOff;

            StageDetectInput in;
            memset(&in, 0, sizeof(in));
            static const char kModPrefixes[] =
                "st_dxfountain_ht\0st_dreamland64_ht\0st_smashville_ht\0"
                "st_greenhill_ht\0st_crayon_noshyguy_ht";
            bool* const modFlags[5] = {
                &in.modFod, &in.modDreamLand, &in.modSmashville, &in.modGreenHill, &in.modCrayon
            };
            const char* mp = kModPrefixes;
            for (int m = 0; m < 5; m++)
            {
                *modFlags[m] = moduleLoadedPrefix(mp);
                while (*mp++ != '\0') {}
            }

            Ground* platLeftGround = NULL;
            Ground* randallGround = NULL;

            Ground* g = stage->m_headGround;
            for (int n = 0; n < kMaxGroundWalk && game::isRam(g); n++, g = g->m_nextGround)
            {
                u16 mdl = g->m_mdlIndex;
                if (in.modFod)
                {
                    if (mdl == 80) { live.spout[0] = g; in.hasSpout80 = true; }
                    if (mdl == 81) { live.spout[1] = g; in.hasSpout81 = true; }
                }
                if (in.modDreamLand && mdl == 2)
                {
                    live.whispy = g;
                    in.hasWhispy2 = true;
                }
                if (in.modSmashville)
                {
                    if (mdl == 80) { live.ashiba[0] = g; in.hasAshiba80 = true; }
                    if (mdl == 81) { live.ashiba[1] = g; in.hasAshiba81 = true; }
                }
                if (in.modGreenHill && mdl == 80)
                {
                    live.ghzPlat = g;
                    if (groundHasNode(g, "furiko3") || groundHasNode(g, "dai"))
                    {
                        in.hasGhzPendulum = true;
                    }
                    else if (groundHasNode(g, "pCube2"))
                    {
                        in.hasDeadLinePlats = true;
                    }
                }
                if (in.modCrayon)
                {
                    if (mdl == 80 && groundHasNode(g, "AKumoAMKasure01") && groundHasNode(g, "AKumoAMKasure01r"))
                    {
                        live.crayonClouds[0] = g;
                        in.hasCrayonClouds80 = true;
                    }
                    if (mdl == 81)
                    {
                        live.crayonClouds[1] = g;
                    }
                }
                if (platLeftGround == NULL && groundChrFrameCount(g) == 3600 && groundHasNode(g, "PlatformLeft"))
                {
                    platLeftGround = g;
                    in.hasPlatformLeft = true;
                    if (groundHasNode(g, "PlatformCenter"))
                    {
                        in.hasPlatformCenter = true;
                    }
                }
                if (randallGround == NULL && groundChrFrameCount(g) >= 1000 && groundHasNode(g, "Randall"))
                {
                    randallGround = g;
                    in.hasRandall = true;
                }
            }

            if (in.hasPlatformLeft)
            {
                addMovingGround(live, platLeftGround);
            }
            else if (in.hasRandall)
            {
                addMovingGround(live, randallGround);
            }
            else if (!in.modFod && !in.modDreamLand && !in.modSmashville && !in.modGreenHill && !in.modCrayon)
            {
                scanCollisionJoints(&live, NULL);
                in.hasGenericMovingColl = live.movingCount > 0;
            }

            live.preset = classifyStagePreset(in);
            live.initialized = true;
            main::setStagePlatformRowPreset(live.preset);
            TM_LOG("stage_options: detected preset %d (stage %08x kind %x initHazOff %d moving %d)\n", live.preset,
                   stage, static_cast<int>(stage->m_stageKind), live.initialHazardOff ? 1 : 0,
                   live.movingCount);
        }

        static void ensureDetected(LiveStage& live)
        {
            Stage* stage = extraStage();
            if (!game::isRam(stage))
            {
                if (live.initialized || live.stage != NULL)
                {
                    restoreGlobalHazardOff(live);
                    memset(&live, 0, sizeof(live));
                    main::setStagePlatformRowPreset(kPresetNone);
                }
                return;
            }
            if (!live.initialized || live.stage != stage)
            {
                int prevPreset = live.initialized ? live.preset : kPresetNone;
                restoreGlobalHazardOff(live);
                detectStage(live);
                if (prevPreset != kPresetNone && live.preset != prevPreset)
                {
                    stageOptionsResetPerStage(main::settings().stageOptions);
                }
            }
        }

        static bool applyAll(LiveStage& live, bool force)
        {
            ensureDetected(live);
            if (!live.initialized || live.preset == kPresetNone)
            {
                return false;
            }

            main::StageOptionsSettings& so = main::settings().stageOptions;
            bool forceNow = force || live.forceReapply;
            live.forceReapply = false;

            u8 platMode = static_cast<u8>(clampPlatformMode(live.preset, so.platformMode));
            u8 prevPlatMode = live.appliedPlatformMode;
            u8 prevFod0 = live.appliedFod[0];
            u8 prevFod1 = live.appliedFod[1];

            bool wantHazardOff = live.initialHazardOff;
            bool hazardChanged = false;
            if (presetHasHazards(live.preset))
            {
                wantHazardOff = resolveHazardOff(so.hazards, live.initialHazardOff);
                hazardChanged = (wantHazardOff != live.appliedHazardOff);
                writeGameHazardOff(wantHazardOff);
            }

            switch (live.preset)
            {
            case kPresetFod:
                applyFodSpout(live, 0, so.fodLeft, wantHazardOff, forceNow || hazardChanged);
                applyFodSpout(live, 1, so.fodRight, wantHazardOff, forceNow || hazardChanged);
                break;
            case kPresetDreamLand:
                applyDreamLand(live, wantHazardOff, platMode, hazardChanged, forceNow);
                break;
            case kPresetSmashville:
                applySmashville(live, wantHazardOff, platMode, forceNow || hazardChanged);
                break;
            case kPresetGreenHill:
            case kPresetDeadLine:
                applyGreenHillOrDeadLine(live, live.preset, wantHazardOff, platMode, forceNow || hazardChanged);
                break;
            case kPresetYoshisIsland:
                applyYoshisIsland(live, wantHazardOff, platMode, forceNow || hazardChanged);
                break;
            case kPresetLuigisMansion:
            case kPresetDelfinoSecret:
            case kPresetYoshisStory:
            case kPresetGenericMoving:
                applyGenericPlatforms(live, live.preset, platMode, wantHazardOff, forceNow);
                break;
            default:
                break;
            }

            live.appliedHazardOff = wantHazardOff;
            live.appliedPlatformMode = platMode;
            return hazardChanged || (platMode != prevPlatMode)
                   || (live.preset == kPresetFod && (live.appliedFod[0] != prevFod0 || live.appliedFod[1] != prevFod1));
        }
    }

    void stageOptionsAttach()
    {
        freeNetPtr(s_live);
        s_live = allocNetArray<LiveStage>(1);
        stageOptionsResetPerStage(main::settings().stageOptions);
        main::setStagePlatformRowPreset(kPresetNone);
    }

    void stageOptionsDetach()
    {
        if (s_live != NULL)
        {
            restoreGlobalHazardOff(*s_live);
            freeNetPtr(s_live);
        }
        stageOptionsResetPerStage(main::settings().stageOptions);
        main::setStagePlatformRowPreset(kPresetNone);
    }

    bool stageOptions(int call)
    {
        LiveStage* const livePtr = s_live;
        if (livePtr == NULL)
        {
            return false;
        }
        LiveStage& live = *livePtr;
        if (call == main::kStageTick || call == main::kStageChanged || call == main::kStageSavestateLoaded)
        {
            if (call == main::kStageSavestateLoaded)
            {
                // Savestate load restores StageInstance memory: re-apply fixed
                // presets and hazard state on this frame, while Freeze preserves
                // the savestate's frozen frame.
                live.forceReapply = true;
            }
            bool layoutChanged = applyAll(live, call != main::kStageTick);
            if (call == main::kStageChanged && layoutChanged)
            {
                stageGeomReset();
#if defined(__MWERKS__) && defined(TM_MODULE_EXTRA) && !defined(TM_MODULE_EXTRA2)
                extra2SwapOp(kE2StageLayoutChanged, NULL, NULL);
#elif !defined(TM_MODULE_EXTRA2) || defined(TM_MODULE_EXTRA_DRILLS)
                if (breakTargetsActive())
                {
                    breakTargetsOnStageLayoutChanged();
                }
                if (drillHudActiveId() != 0)
                {
                    drillPracticeReset();
                }
#elif defined(TM_MODULE_EXTRA_CHAR)
                if (charTrainingActive())
                {
                    charTrainingReset();
                }
#endif
                u8 preset = ui::pages::scenarioMenuState()->preset;
                if (preset == ui::pages::kPresetShieldDrop || preset == ui::pages::kPresetSlideOff
                    || preset == ui::pages::kPresetTechchase)
                {
                    main::extraScenarioCall(main::kScenarioResetNow);
                }
            }
            return live.preset != kPresetNone;
        }
        ensureDetected(live);
        switch (call)
        {
        case main::kStagePage:
            return presetAnyOption(live.preset);
        case main::kStageHazardsRow:
            return presetHasHazards(live.preset);
        case main::kStagePlatformsRow:
            return presetHasPlatforms(live.preset);
        case main::kStageFodRow:
            return presetHasFod(live.preset);
        default:
            return false;
        }
    }

    void stageOptionsDiState(DiStageLiveState& out)
    {
        memset(&out, 0, sizeof(out));
        if (s_live == NULL || !s_live->initialized)
        {
            return;
        }
        if (s_live->preset == kPresetDreamLand && !s_live->appliedHazardOff && game::isRam(s_live->whispy))
        {
            u8 st = *(reinterpret_cast<const u8*>(s_live->whispy) + kWhispyStateOffset);
            if (st == kWhispyStateBlowRight || st == kWhispyStateBlowLeft)
            {
                out.whispyState = st;
            }
        }
        else if (s_live->preset == kPresetSmashville && s_live->appliedPlatformMode == 0u && game::isRam(s_live->ashiba[0]))
        {
            out.svMoving = 1u;
            out.svHazardOff = s_live->appliedHazardOff ? 1u : 0u;
            out.svPhase = s_live->ashiba[0]->getMotionFrame(0);
        }
        else if (s_live->preset == kPresetFod && !s_live->appliedHazardOff)
        {
            for (int side = 0; side < 2; side++)
            {
                Ground* sp = s_live->spout[side];
                if (!game::isRam(sp) || s_live->appliedFod[side] != main::kFodDefault)
                {
                    continue;
                }
                float curY = fodWorldYForFrame(sp->getMotionFrame(0));
                float tgtY = fodWorldYForFrame(*reinterpret_cast<const float*>(reinterpret_cast<const u8*>(sp) + kSpoutTargetFrameOffset));
                if (math::absf(tgtY - curY) > 0.25f)
                {
                    out.fodMovingMask |= static_cast<u8>(1u << side);
                    out.fodCurY[side] = curY;
                    out.fodTgtY[side] = tgtY;
                }
            }
        }
    }
}
}
