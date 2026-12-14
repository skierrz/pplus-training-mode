#include "extra/lab_aids.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <cstdio>
#include <ft/fighter.h>
#include <gm/gm_global.h>
#include <so/posture/so_posture_module_impl.h>
#include <so/so_module_accesser.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "extra/auto_fade.h"
#include "extra/curated_isolation_core.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/stage_geom.h"
#include "extra/study_tools.h"
#include "extra/threat_range_core.h"
#include "main/cpu/fighter_input.h"
#include "main/cpu/view.h"
#include "main/display/display.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/match.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/osd.h"
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/frame.h"
#include "shared/game/mem.h"
#include "shared/game/menu_sound.h"
#include "shared/game/status_ids.h"
#include "shared/math_util.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kParamDashSpeed = 3005u,
            kParamRunSpeedMax = 3008u,
            kParamJumpSpeedY = 3013u,
            kParamAirAccelY = 3023u,
            kParamAirSpeedX = 3029u,
            kParamHeight = 3044u,
            kParamShieldRadius = 3046u,
            kRaBitReflectPs = 0x2200000Au, // RA-Bit[10]: P+ projectile powershield reflect
            kLedgeRecentWindow = 45u,
            kWarmupCompleteHold = 240u,
            kCpuFollowMaxFrames = kThreatJumpFollowMaxFrames
        };

#if TM_TEST_TELEMETRY
        enum { kLabAidsDebugMagic = 0x544D5742u }; // "TMWB"
        struct LabAidsDebugBlock {
            u32 magic;             // +0x00 "TMWB"
            u32 frame;             // +0x04
            u8 threatRangeMode;    // +0x08
            u8 threatTriggerMode;  // +0x09
            u8 activeZone;         // +0x0A
            u8 lastFiredAction;    // +0x0B
            u32 triggerFireCount;  // +0x0C
            u32 bubbleDrawCount;   // +0x10
            u8 warmupPhase;        // +0x14
            u8 warmupPreset;       // +0x15
            u8 warmupStageIdx;     // +0x16
            u8 warmupPassPct;      // +0x17
            u16 warmupStageReps;   // +0x18
            u16 warmupTotalReps;   // +0x1A
            u32 warmupDrawCount;   // +0x1C
        };
        TM_STATIC_ASSERT(sizeof(LabAidsDebugBlock) == 0x20, tm_lab_aids_debug_block_size);
#endif

        struct LabAidsNet {
#if TM_TEST_TELEMETRY
            LabAidsDebugBlock debug;
#endif
            ThreatTriggerState trigState[game::kMaxFighters];
            WarmupPlaylistState warmup;
            WarmupMechIsolator warmupMechIso;
            u16 warmupCompleteTimer;
            u16 ledgeRecentFrames;
            u8 lastTrigPreset;
            u8 prevHmnStatusValid;
            u8 prevHmnDamageValid;
            u8 prevCpuDamageValid;
            u8 prevHmnPs;
            u8 cpuFollowFrames[game::kMaxFighters];
            u8 cpuFollowAction[game::kMaxFighters];
            u8 pad[3];
            s16 prevHmnStatus;
            s16 prevHmnDamage;
            s16 prevCpuDamage;
            s16 padS16;
            float cpuFollowToward[game::kMaxFighters];
            s32 cpuFollowLastFrame[game::kMaxFighters];
            StageGeometry cachedGeom;
            u8 geomValid;
            u8 pad2[3];
        };

        LabAidsNet s_netBuf;
        LabAidsNet* s_net = NULL;

        gfx::Rgba withAlpha(gfx::Rgba c, u8 a)
        {
            return (c & 0xFFFFFF00u) | static_cast<u32>(a);
        }

        bool isFighterOutOfPlay(int status)
        {
            return status == game::kStatusDead || status == game::kStatusRebirth;
        }

        bool isFighterAirborne(int status)
        {
            return (status >= game::kStatusJumpAerial && status <= game::kStatusFallSpecial)
                   || status == game::kStatusJump || status == game::kStatusAttackAir
                   || status == game::kStatusEscapeAir || status == game::kStatusDamageFall
                   || (status >= game::kStatusDamageFly && status <= game::kStatusDamageFlyRoll);
        }

        bool readFighterThreatPhysics(const game::FighterRef& ref, const game::FighterState& fs,
                                      ThreatAttackerPhysics& out)
        {
            memset(&out, 0, sizeof(out));
            if (ref.fighter == NULL || !game::isRam(ref.fighter))
            {
                return false;
            }
            out.x = fs.x;
            out.y = fs.y;
            const soModuleEnumeration* fm = game::fighterModules(ref.fighter);
            float lr = 1.0f;
            if (fm != NULL && game::isRam(fm->m_postureModule))
            {
                lr = fm->m_postureModule->getLr() < 0.0f ? -1.0f : 1.0f;
            }
            out.facing = lr;
            out.dashSpeed = 2.0f;
            out.runSpeed = 1.8f;
            out.airSpeed = 1.0f;
            out.jumpHeight = 28.0f;
            out.bodyHeight = 14.0f;
            out.groundReach = 12.5f;
            out.aerialReach = 11.0f;

            soModuleAccesser* ma = ref.fighter->m_moduleAccesser;
            if (game::isRam(ma))
            {
                float ds = extraConstFloat(ma, kParamDashSpeed);
                float rs = extraConstFloat(ma, kParamRunSpeedMax);
                float as = extraConstFloat(ma, kParamAirSpeedX);
                float jy = extraConstFloat(ma, kParamJumpSpeedY);
                float gr = extraConstFloat(ma, kParamAirAccelY);
                float ht = extraConstFloat(ma, kParamHeight);
                float sr = extraConstFloat(ma, kParamShieldRadius);
                if (ds > 0.2f && ds < 8.0f) out.dashSpeed = ds;
                if (rs > 0.2f && rs < 8.0f) out.runSpeed = rs;
                if (as > 0.1f && as < 6.0f) out.airSpeed = as;
                if (jy > 0.5f && jy < 8.0f && gr > 0.01f && gr < 1.0f)
                {
                    out.jumpHeight = math::clampf((jy * jy) / (2.0f * gr), 12.0f, 68.0f);
                }
                if (ht > 4.0f && ht < 38.0f) out.bodyHeight = ht;
                if (sr > 3.0f && sr < 24.0f)
                {
                    out.groundReach = math::clampf(sr * 1.15f + 4.5f, 10.0f, 24.0f);
                    out.aerialReach = math::clampf(sr * 1.00f + 3.5f, 8.5f, 20.0f);
                }
            }
            return true;
        }

        u8 classifyLedgeCue(int status)
        {
            if (status == game::kStatusCliffCatchMove || status == game::kStatusCliffCatch
                || status == game::kStatusCliffWait)
            {
                return kLedgeCueHanging;
            }
            if (status == game::kStatusCliffClimb)
            {
                return kLedgeCueNormal;
            }
            if (status == game::kStatusCliffEscape)
            {
                return kLedgeCueRoll;
            }
            if (status == game::kStatusCliffJump1 || status == game::kStatusCliffJump2)
            {
                return kLedgeCueJump;
            }
            if (status == game::kStatusCliffAttack)
            {
                return kLedgeCueAttack;
            }
            return kLedgeCueNone;
        }

        void unitPoint32(int idx, float& ux, float& uy)
        {
            static const float kC[9] = {
                1.0000000f, 0.9807853f, 0.9238795f, 0.8314696f, 0.7071068f,
                0.5555702f, 0.3826834f, 0.1950903f, 0.0000000f
            };
            int i = idx & 31;
            int q = i >> 3;
            int k = i & 7;
            if (q == 0) { ux = kC[k]; uy = kC[8 - k]; }
            else if (q == 1) { ux = -kC[8 - k]; uy = kC[k]; }
            else if (q == 2) { ux = -kC[k]; uy = -kC[8 - k]; }
            else { ux = kC[8 - k]; uy = -kC[k]; }
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void drawCircleBubble3d(float cx, float cy, float rad, gfx::Rgba fillCol, gfx::Rgba rimCol, u8 lineW,
                                bool dashed)
        {
            if (rad <= 0.5f)
            {
                return;
            }
            // Subtle translucent fan fill (32 segments -> silky-smooth on 480i & HD).
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 34);
            gfx::vertex(cx, cy, fillCol);
            for (int i = 0; i <= 32; i++)
            {
                float ux, uy;
                unitPoint32(i, ux, uy);
                gfx::vertex(cx + ux * rad, cy + uy * rad, fillCol);
            }
            GXEnd();

            // Crisp single-pass perimeter outline (solid for P1/solo, 16 crisp dashes for CPU in Both).
            if (dashed)
            {
                gfx::lineBegin(GX_LINES, 32, lineW);
                for (int i = 0; i < 32; i += 2)
                {
                    float ux0, uy0, ux1, uy1;
                    unitPoint32(i, ux0, uy0);
                    unitPoint32(i + 1, ux1, uy1);
                    gfx::vertex(cx + ux0 * rad, cy + uy0 * rad, rimCol);
                    gfx::vertex(cx + ux1 * rad, cy + uy1 * rad, rimCol);
                }
                GXEnd();
            }
            else
            {
                gfx::lineBegin(GX_LINESTRIP, 33, lineW);
                for (int i = 0; i <= 32; i++)
                {
                    float ux, uy;
                    unitPoint32(i, ux, uy);
                    gfx::vertex(cx + ux * rad, cy + uy * rad, rimCol);
                }
                GXEnd();
            }
        }

        void drawCapsuleBubble3d(float ax, float ay, float bx, float by, float rad,
                                 gfx::Rgba fillCol, gfx::Rgba rimCol, u8 lineW, bool dashed)
        {
            if (rad <= 0.5f)
            {
                return;
            }
            // Horizontal capsule (ax..bx at shared y = ay == by).
            float xLo = ax < bx ? ax : bx;
            float xHi = ax < bx ? bx : ax;
            float cy = 0.5f * (ay + by);
            if (xHi - xLo < 0.25f)
            {
                drawCircleBubble3d(xLo, cy, rad, fillCol, rimCol, lineW, dashed);
                return;
            }

            // 34-vertex closed stadium perimeter (17 pts right cap + 17 pts left cap).
            // unitPoint32(i): 24..32..8 = -Y -> +X -> +Y (right cap); 8..24 = +Y -> -X -> -Y (left cap).
            float px[35];
            float py[35];
            for (int i = 0; i < 17; i++)
            {
                float ux, uy;
                unitPoint32(24 + i, ux, uy);
                px[i] = xHi + ux * rad;
                py[i] = cy + uy * rad;
            }
            for (int i = 0; i < 17; i++)
            {
                float ux, uy;
                unitPoint32(8 + i, ux, uy);
                px[17 + i] = xLo + ux * rad;
                py[17 + i] = cy + uy * rad;
            }
            px[34] = px[0];
            py[34] = py[0];

            // Translucent interior fan from capsule center.
            float midX = 0.5f * (xLo + xHi);
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 36);
            gfx::vertex(midX, cy, fillCol);
            for (int i = 0; i <= 34; i++)
            {
                gfx::vertex(px[i], py[i], fillCol);
            }
            GXEnd();

            // Crisp single-pass perimeter outline (solid for P1/solo, dashed for CPU in Both).
            if (dashed)
            {
                // Symmetric alternating dashes on both semicircles AND both horizontal flats
                // so CPU Burst/Poke capsules close cleanly on all four sides.
                static const u8 kCapIdx[8] = {0u, 2u, 4u, 6u, 9u, 11u, 13u, 15u};
                float span = xHi - xLo;
                float cycle = math::maxf(0.45f * rad, 3.0f);
                int flatN = f2i(span / cycle);
                if (flatN < 1)
                {
                    flatN = 1;
                }
                if (flatN > 12)
                {
                    flatN = 12;
                }
                float step = span / i2f(2 * flatN + 1);
                u16 vertCount = static_cast<u16>((16 + 2 * flatN) * 2);
                gfx::lineBegin(GX_LINES, vertCount, lineW);
                for (int k = 0; k < 8; k++)
                {
                    int i = static_cast<int>(kCapIdx[k]);
                    gfx::vertex(px[i], py[i], rimCol);
                    gfx::vertex(px[i + 1], py[i + 1], rimCol);
                    int j = 17 + i;
                    gfx::vertex(px[j], py[j], rimCol);
                    gfx::vertex(px[j + 1], py[j + 1], rimCol);
                }
                for (int k = 0; k < flatN; k++)
                {
                    float da = xLo + i2f(2 * k + 1) * step;
                    float db = xLo + i2f(2 * k + 2) * step;
                    gfx::vertex(da, cy + rad, rimCol);
                    gfx::vertex(db, cy + rad, rimCol);
                    gfx::vertex(da, cy - rad, rimCol);
                    gfx::vertex(db, cy - rad, rimCol);
                }
                GXEnd();
            }
            else
            {
                gfx::lineBegin(GX_LINESTRIP, 35, lineW);
                for (int i = 0; i <= 34; i++)
                {
                    gfx::vertex(px[i], py[i], rimCol);
                }
                GXEnd();
            }
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        bool warmupStageMatchesEvent(const WarmupStageDef& stg, u8 ev)
        {
            if (stg.modeKind == kWarmupModeSkillDrill)
            {
                if (stg.modeId == drills::kDrillWavedash) return ev == kWarmupEvWavedash;
                if (stg.modeId == drills::kDrillLCancel) return ev == kWarmupEvLCancel;
                if (stg.modeId == drills::kDrillRar) return ev == kWarmupEvRar;
                if (stg.modeId == drills::kDrillLedgedash) return ev == kWarmupEvLedgedash;
                if (stg.modeId == drills::kDrillPowershield) return ev == kWarmupEvPowershield;
                if (stg.modeId == drills::kDrillRecoverySweetspot) return ev == kWarmupEvLedgeSweetspot;
                return false;
            }
            if (stg.modeId == kWarmupScenShieldDrop) return ev == kWarmupEvShieldDrop;
            if (stg.modeId == kWarmupScenShieldPressure) return ev == kWarmupEvOosAction;
            if (stg.modeId == kWarmupScenCrouchCancel) return ev == kWarmupEvCrouchCancel;
            if (stg.modeId == kWarmupScenLedgetech) return ev == kWarmupEvLedgetech;
            if (stg.modeId == kWarmupScenEdgeguard) return ev == kWarmupEvEdgeguardHit;
            return false;
        }

        void stepWarmupLiveDetectors(LabAidsNet& net)
        {
            const WarmupStageDef* cur = warmupCurrentStage(net.warmup);
            if (cur == NULL || net.warmup.phase != kWarmupRunning)
            {
                return;
            }
            game::FighterRef refs[game::kMaxFighters];
            int n = game::listFighters(refs, game::kMaxFighters);
            int hIdx = -1;
            int cIdx = -1;
            for (int i = 0; i < n; i++)
            {
                if (!refs[i].cpu && hIdx < 0) hIdx = i;
                else if (refs[i].cpu && cIdx < 0) cIdx = i;
            }
            if (hIdx < 0)
            {
                return;
            }
            game::FighterState hfs;
            if (!game::readState(refs[hIdx], hfs))
            {
                return;
            }
            s16 st = static_cast<s16>(hfs.status);
            s16 prev = net.prevHmnStatusValid != 0u ? net.prevHmnStatus : st;
            net.prevHmnStatus = st;
            net.prevHmnStatusValid = 1u;
            s16 curHmnDmg = static_cast<s16>(f2i(hfs.damage));
            bool hmnTookHit = (net.prevHmnDamageValid != 0u && curHmnDmg > net.prevHmnDamage);
            net.prevHmnDamage = curHmnDmg;
            net.prevHmnDamageValid = 1u;

            if (st == game::kStatusCliffCatchMove || st == game::kStatusCliffCatch
                || st == game::kStatusCliffWait)
            {
                net.ledgeRecentFrames = kLedgeRecentWindow;
            }
            else if (net.ledgeRecentFrames > 0u)
            {
                net.ledgeRecentFrames--;
            }

            // Inspect intra-frame tracker events so Wavedash / L-Cancel / RAR /
            // Ledgedash reps count even when OSDs and Input Timing Bar are Off.
            const game::Tracked* ht = game::trackedEntry(refs[hIdx].entryId);
            if (ht != NULL && ht->eventCount > 0u)
            {
                u8 evN = ht->eventCount < game::kMaxEvents ? ht->eventCount : static_cast<u8>(game::kMaxEvents);
                for (u8 i = 0u; i < evN; i++)
                {
                    s16 es = ht->events[i].status;
                    s16 ep = ht->events[i].prev;
                    if (es == game::kStatusLandingFallSpecial && ep == game::kStatusEscapeAir)
                    {
                        labAidsNotifyTechRep(kWarmupEvWavedash, true);
                        if (net.ledgeRecentFrames > 0u)
                        {
                            labAidsNotifyTechRep(kWarmupEvLedgedash, true);
                            net.ledgeRecentFrames = 0u;
                        }
                    }
                    else if (es == game::kStatusLandingAttackAir)
                    {
                        bool lcHit = ht->events[i].lCancel > 0;
                        labAidsNotifyTechRep(kWarmupEvLCancel, lcHit);
                    }
                    else if (es == game::kStatusJumpSquat && ep == game::kStatusTurnRun)
                    {
                        labAidsNotifyTechRep(kWarmupEvRar, true);
                    }
                }
            }

            // Powershield: P+ 3.2.1b physical LA-Bit[96] (gated to GuardDamage because
            // P+ only clears LA-Bit[96] on the next Guard_On) or projectile RA-Bit[10].
            bool psNow = false;
            game::Body hBody;
            if (st == game::kStatusGuardDamage && game::readBody(refs[hIdx].fighter, hBody) && hBody.powershield)
            {
                psNow = true;
            }
            else if (st == game::kStatusGuardOn || st == game::kStatusGuard || st == game::kStatusGuardDamage)
            {
                const soModuleEnumeration* hm = game::fighterModules(refs[hIdx].fighter);
                if (hm != NULL && game::isRam(hm->m_workManageModule)
                    && hm->m_workManageModule->isFlag(kRaBitReflectPs))
                {
                    psNow = true;
                }
            }
            if (psNow && net.prevHmnPs == 0u)
            {
                labAidsNotifyTechRep(kWarmupEvPowershield, true);
            }
            net.prevHmnPs = psNow ? 1u : 0u;

            // Crouch Cancel: genuine hit absorbed while crouching (no whiff false positives).
            bool crouched = (st == game::kStatusSquat || st == game::kStatusSquatWait || st == game::kStatusSquatRv
                             || prev == game::kStatusSquatWait);
            if ((st != prev && prev == game::kStatusSquatWait && st == game::kStatusDamage)
                || (hmnTookHit && crouched))
            {
                labAidsNotifyTechRep(kWarmupEvCrouchCancel, true);
            }

            if (st != prev)
            {
                // Shield Drop: Guard -> Pass.
                if (st == game::kStatusPass
                    && (prev == game::kStatusGuardOn || prev == game::kStatusGuard
                        || prev == game::kStatusGuardOff || prev == game::kStatusGuardDamage))
                {
                    labAidsNotifyTechRep(kWarmupEvShieldDrop, true);
                }
                // Out-of-Shield counter action: Guard -> JumpSquat / Grab / UpB / UpSmash / Escape.
                if ((prev == game::kStatusGuardOn || prev == game::kStatusGuard || prev == game::kStatusGuardDamage)
                    && (st == game::kStatusJumpSquat || st == game::kStatusCatch || st == game::kStatusAttackHi4
                        || st == game::kStatusSpecialHi || st == game::kStatusEscape
                        || st == game::kStatusEscapeF || st == game::kStatusEscapeB))
                {
                    labAidsNotifyTechRep(kWarmupEvOosAction, true);
                }
                // Ledge Sweetspot: entering CliffCatch / CliffCatchMove.
                if ((st == game::kStatusCliffCatch || st == game::kStatusCliffCatchMove)
                    && prev != game::kStatusCliffCatch && prev != game::kStatusCliffCatchMove)
                {
                    labAidsNotifyTechRep(kWarmupEvLedgeSweetspot, true);
                }
                // Ledgetech: PassiveWall / PassiveWallJump.
                if (st == game::kStatusPassiveWall || st == game::kStatusPassiveWallJump)
                {
                    labAidsNotifyTechRep(kWarmupEvLedgetech, true);
                }
            }

            // Edgeguard hit detection against CPU.
            if (cIdx >= 0)
            {
                game::FighterState cfs;
                if (game::readState(refs[cIdx], cfs))
                {
                    s16 curDmg = static_cast<s16>(f2i(cfs.damage));
                    if (net.prevCpuDamageValid != 0u && curDmg > net.prevCpuDamage)
                    {
                        if (net.geomValid != 0u && net.cachedGeom.floor.valid
                            && (cfs.x < net.cachedGeom.floor.leftX || cfs.x > net.cachedGeom.floor.rightX))
                        {
                            labAidsNotifyTechRep(kWarmupEvEdgeguardHit, true);
                        }
                    }
                    net.prevCpuDamage = curDmg;
                    net.prevCpuDamageValid = 1u;
                }
            }
        }

#if TM_TEST_TELEMETRY
        void syncLabAidsDebug(LabAidsNet& net)
        {
            const main::Settings& s = main::settings();
            net.debug.magic = kLabAidsDebugMagic;
            net.debug.frame = game::frameCounter();
            net.debug.threatRangeMode = s.inputViewerOpts.threatRange;
            net.debug.threatTriggerMode = s.inputViewerOpts.threatTrigger;
            u32 totalFires = 0u;
            u8 lastAct = kTrigActNone;
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                totalFires += net.trigState[i].fireCount;
                if (net.trigState[i].lastFiredAction != kTrigActNone)
                {
                    lastAct = net.trigState[i].lastFiredAction;
                }
            }
            net.debug.lastFiredAction = lastAct;
            net.debug.triggerFireCount = totalFires;
            net.debug.warmupPhase = net.warmup.phase;
            net.debug.warmupPreset = net.warmup.presetId;
            net.debug.warmupStageIdx = net.warmup.stageIndex;
            net.debug.warmupPassPct = warmupTotalPassRatePct(net.warmup);
            net.debug.warmupStageReps = net.warmup.stageRepsDone;
            net.debug.warmupTotalReps = net.warmup.totalRepsDone;
        }
#endif

        void resetAllTriggers(LabAidsNet& net)
        {
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                threatTriggerReset(net.trigState[i]);
                net.cpuFollowFrames[i] = 0u;
                net.cpuFollowAction[i] = kTrigActNone;
                net.cpuFollowToward[i] = 1.0f;
                net.cpuFollowLastFrame[i] = -1000;
            }
        }
    }

    void labAidsAttach()
    {
        memset(&s_netBuf, 0, sizeof(s_netBuf));
        s_net = &s_netBuf;
        resetAllTriggers(*s_net);
        warmupReset(s_net->warmup);
#if TM_TEST_TELEMETRY
        syncLabAidsDebug(*s_net);
#endif
    }

    void labAidsDetach()
    {
        if (s_net != NULL)
        {
            warmupMechIsolateExit(s_net->warmupMechIso, main::settings());
#if TM_TEST_TELEMETRY
            s_net->debug.magic = 0u;
#endif
        }
        s_net = NULL;
    }

    void labAidsResetTransient()
    {
        if (s_net == NULL)
        {
            return;
        }
        resetAllTriggers(*s_net);
        s_net->ledgeRecentFrames = 0u;
        s_net->prevHmnStatusValid = 0u;
        s_net->prevHmnDamageValid = 0u;
        s_net->prevCpuDamageValid = 0u;
        s_net->prevHmnPs = 0u;
        s_net->geomValid = 0u;
    }

    void labAidsFrame()
    {
        LabAidsNet* net = s_net;
        if (net == NULL)
        {
            return;
        }
        const game::MatchState& match = game::matchState();
        if (!match.running || !match.training)
        {
            return;
        }
        const main::Settings& s = main::settings();
        if (s.inputViewerOpts.threatTrigger != net->lastTrigPreset)
        {
            net->lastTrigPreset = s.inputViewerOpts.threatTrigger;
            resetAllTriggers(*net);
        }
        if (net->geomValid == 0u)
        {
            if (queryStageGeometry(net->cachedGeom, false, false))
            {
                net->geomValid = 1u;
            }
        }
        bool liveFrame = !match.paused && !game::frozen() && !lab::menuOpen() && !studyToolsVisible();
        if (net->warmup.phase == kWarmupRunning || net->warmup.phase == kWarmupAdvancing)
        {
            curatedClearFighterMechOverrides(main::settings());
            u8 prevPhase = net->warmup.phase;
            warmupStepFrame(net->warmup, liveFrame);
            if (prevPhase == kWarmupRunning && net->warmup.phase == kWarmupAdvancing)
            {
                if (autoFadeCurrentFlags().playCue)
                {
                    game::playDrillSuccessCue(s.controls.drillSuccessSound);
                }
            }
            if (net->warmup.playlistFinishedThisFrame != 0u)
            {
                warmupMechIsolateExit(net->warmupMechIso, main::settings());
                net->warmupCompleteTimer = kWarmupCompleteHold;
                if (autoFadeCurrentFlags().playCue)
                {
                    game::playDrillSuccessCue(s.controls.drillSuccessSound);
                }
            }
            if (liveFrame && net->warmup.phase == kWarmupRunning)
            {
                stepWarmupLiveDetectors(*net);
            }
        }
        else if (net->warmup.phase == kWarmupComplete && net->warmupCompleteTimer > 0u && liveFrame)
        {
            net->warmupCompleteTimer--;
        }
#if TM_TEST_TELEMETRY
        syncLabAidsDebug(*net);
#endif
    }

    bool labAidsWants3dDraw()
    {
        if (s_net == NULL || !game::matchState().training || main::settings().inputViewerOpts.threatRange == 0u)
        {
            return false;
        }
        return autoFadeCurrentFlags().showOverlay;
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void labAidsDraw3d(const game::MatchState& match)
    {
        LabAidsNet* net = s_net;
        if (net == NULL || !match.running || !match.training || match.paused || lab::menuOpen()
            || studyToolsVisible() || !labAidsWants3dDraw())
        {
            return;
        }
        const u8 whoMask = main::settings().inputViewerOpts.threatRange;
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        if (n <= 0)
        {
            return;
        }
        game::FighterState states[game::kMaxFighters];
        bool valid[game::kMaxFighters];
        for (int i = 0; i < n; i++)
        {
            valid[i] = game::readState(refs[i], states[i]) && !isFighterOutOfPlay(states[i].status);
        }

        gfCameraManager* cam = beginWorld3dPass();
        if (cam == NULL)
        {
            return;
        }

        const gmGlobalModeMelee* mm =
            (game::isRam(g_GameGlobal) && game::isRam(g_GameGlobal->m_modeMelee)) ? g_GameGlobal->m_modeMelee : NULL;
        const bool isTeams = mm != NULL && mm->m_meleeInitData.m_isTeams;
        s8 teams[game::kMaxFighters];
        for (int i = 0; i < n; i++)
        {
            teams[i] = (isTeams && refs[i].playerNo >= 0 && refs[i].playerNo < MAX_PLAYERS)
                           ? mm->m_playersInitData[refs[i].playerNo].m_teamNo
                           : static_cast<s8>(-1);
        }

        const u8 cbMode = ui::activeColorblindMode();
        const gfx::Rgba basePoke = ui::stateColor(ui::kStateColorStrike, cbMode);
        const gfx::Rgba baseBurst = ui::stateColor(ui::kStateColorStun, cbMode);
        const gfx::Rgba baseAntiAir = ui::stateColor(ui::kStateColorStartup, cbMode);

        bool drewAny = false;
        for (int i = 0; i < n; i++)
        {
            if (!valid[i])
            {
                continue;
            }
            u8 bit = refs[i].cpu ? static_cast<u8>(display::kWhoCpu) : static_cast<u8>(display::kWhoHuman);
            if ((whoMask & bit) == 0u)
            {
                continue;
            }
            ThreatAttackerPhysics phys;
            if (!readFighterThreatPhysics(refs[i], states[i], phys))
            {
                continue;
            }
            ThreatBubbleSet bubbles;
            if (!computeThreatBubbles(phys, bubbles))
            {
                continue;
            }

            // Check if any opponent stands inside each zone to brighten rim cleanly.
            const float sampleOffY = math::clampf(phys.bodyHeight * 0.45f, 3.5f, 7.0f);
            u32 oppMask = 0u;
            for (int j = 0; j < n; j++)
            {
                if (!threatIsOpponent(i, j, valid[j], isTeams, teams[i], teams[j]))
                {
                    continue;
                }
                oppMask |= threatZoneMask(bubbles, states[j].x, states[j].y + sampleOffY, 0.0f);
            }

            // Differentiate P1 (solid rim) vs CPU (dashed rim + quieter fill) when Both are on.
            bool dashed = (whoMask == display::kWhoBoth) && refs[i].cpu;
            u8 idleFillA = dashed ? 0x10u : 0x1Eu;
            u8 hotFillA = dashed ? 0x24u : 0x36u;
            u8 idleRimA = dashed ? 0xE6u : 0xF0u;
            u8 hotRimA = 0xFFu;

            // Draw order: outermost Burst -> elevated Anti-Air -> innermost Poke.
            if (bubbles.burst.valid != 0u)
            {
                bool hot = (oppMask & kThreatMaskBurst) != 0u;
                drawCapsuleBubble3d(bubbles.burst.capsule.ax, bubbles.burst.capsule.ay,
                                    bubbles.burst.capsule.bx, bubbles.burst.capsule.by,
                                    bubbles.burst.capsule.radius,
                                    withAlpha(baseBurst, hot ? hotFillA : idleFillA),
                                    withAlpha(baseBurst, hot ? hotRimA : idleRimA),
                                    hot ? 18 : 14, dashed);
            }
            if (bubbles.antiAir.valid != 0u)
            {
                bool hot = (oppMask & kThreatMaskAntiAir) != 0u;
                drawCircleBubble3d(bubbles.antiAir.circle.cx, bubbles.antiAir.circle.cy,
                                   bubbles.antiAir.circle.radius,
                                   withAlpha(baseAntiAir, hot ? hotFillA : idleFillA),
                                   withAlpha(baseAntiAir, hot ? hotRimA : idleRimA),
                                   hot ? 18 : 14, dashed);
            }
            if (bubbles.poke.valid != 0u)
            {
                bool hot = (oppMask & kThreatMaskPoke) != 0u;
                drawCapsuleBubble3d(bubbles.poke.capsule.ax, bubbles.poke.capsule.ay,
                                    bubbles.poke.capsule.bx, bubbles.poke.capsule.by,
                                    bubbles.poke.capsule.radius,
                                    withAlpha(basePoke, hot ? hotFillA : idleFillA),
                                    withAlpha(basePoke, hot ? hotRimA : idleRimA),
                                    hot ? 18 : 15, dashed);
            }
            drewAny = true;
        }

        endWorld3dPass(cam, false);
#if TM_TEST_TELEMETRY
        if (drewAny)
        {
            net->debug.bubbleDrawCount++;
        }
#else
        (void)drewAny;
#endif
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    bool labAidsWants2dDraw(const game::MatchState& match)
    {
        if (s_net == NULL || !match.running || !match.training || match.paused || lab::menuOpen()
            || studyToolsVisible())
        {
            return false;
        }
        u8 ph = s_net->warmup.phase;
        return ph == kWarmupRunning || ph == kWarmupAdvancing
               || (ph == kWarmupComplete && s_net->warmupCompleteTimer > 0u);
    }

    ui::layout::Box labAidsTopBandBox(const game::MatchState& match, bool wide)
    {
        if (!labAidsWants2dDraw(match))
        {
            return ui::layout::none();
        }
        const float xs = ui::layout::xsOf(wide);
        const bool timerVis = main::settings().display.hud != main::kMatchHudOff;
        if (s_net->warmup.phase == kWarmupComplete)
        {
            float cy = timerVis ? 78.0f : 56.0f;
            float w = 360.0f * xs;
            return ui::layout::box(320.0f - 0.5f * w, cy - 4.0f, w, 40.0f);
        }
        float w = (wide ? 276.0f : 236.0f) * xs;
        bool timingOn = main::settings().osd.timingBar != main::kTimingBarOff
                        && autoFadeCurrentFlags().showTimingBar;
        float y0 = timerVis ? (timingOn ? 106.0f : 70.0f) : (timingOn ? 68.0f : 26.0f);
        return ui::layout::box(ui::style::snapPx(320.0f - 0.5f * w), y0, w, 28.0f);
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void labAidsDraw2d(const game::MatchState& match)
    {
        LabAidsNet* net = s_net;
        if (net == NULL || !labAidsWants2dDraw(match))
        {
            return;
        }
        const WarmupPlaylistState& wst = net->warmup;
        const bool wide = gfx::widescreen();
        const float xs = ui::layout::xsOf(wide);
        const u8 cbMode = ui::activeColorblindMode();
        const gfx::Rgba cGood = ui::gradeColor(ui::kGradeGood, cbMode);
        const gfx::Rgba cGold = ui::gradeColor(ui::kGradeOkay, cbMode);

        const bool timerVis = main::settings().display.hud != main::kMatchHudOff;

        // Frameless Smash Stadium open-sky completion banner (zero pause-menu box).
        if (wst.phase == kWarmupComplete)
        {
            float alpha = net->warmupCompleteTimer < 30u ? (i2f(net->warmupCompleteTimer) / 30.0f) : 1.0f;
            float cy = timerVis ? 78.0f : 56.0f;
            drawOutlinedCapCenter(320.0f, cy, "WARM-UP COMPLETE", cGold, 16.0f, 360.0f * xs, alpha);
            u8 clearedStages = 0u;
            for (u8 i = 0u; i < wst.stageCount && i < kWarmupMaxStages; i++)
            {
                if (wst.history[i].completed != 0u)
                {
                    clearedStages++;
                }
            }
            char sub[48];
            const char* repWord = wst.totalRepsDone == 1u ? "Rep" : "Reps";
            snprintf(sub, sizeof(sub), "%u/%u Cleared - %u %s (%u%% Pass)",
                     static_cast<unsigned>(clearedStages), static_cast<unsigned>(wst.stageCount),
                     static_cast<unsigned>(wst.totalRepsDone), repWord,
                     static_cast<unsigned>(warmupTotalPassRatePct(wst)));
            drawShadowCapCenterAlpha(320.0f, cy + 24.0f, sub, 0xF2F2F2FFu, 9.0f, 340.0f * xs, alpha);
#if TM_TEST_TELEMETRY
            net->debug.warmupDrawCount++;
#endif
            return;
        }

        // Lean pure neutral monochrome top progress strip (0x10101090u, zero side-tab bars).
        const WarmupStageDef* cur = warmupCurrentStage(wst);
        if (cur == NULL)
        {
            return;
        }
        float w = (wide ? 276.0f : 236.0f) * xs;
        float h = 28.0f;
        float x0 = ui::style::snapPx(320.0f - 0.5f * w);
        // Sit cleanly below native Match Timer (y ~ 34..64) and below Input Timing Bar when visible.
        bool timingOn = main::settings().osd.timingBar != main::kTimingBarOff
                        && autoFadeCurrentFlags().showTimingBar;
        float y0 = timerVis ? (timingOn ? 106.0f : 70.0f) : (timingOn ? 68.0f : 26.0f);
        float alpha = osd::fighterOcclusionAlpha(x0, y0, x0 + w, y0 + h);

        float padX = 8.0f * xs;
        char leftBuf[40];
        char repBuf[16];
        char timeBuf[16];
        timeBuf[0] = '\0';
        float ratio = 0.0f;
        gfx::Rgba fillCol = cGood;

        if (wst.phase == kWarmupAdvancing)
        {
            const char* nextTitle = (static_cast<u8>(wst.stageIndex + 1u) < wst.stageCount)
                                        ? wst.stages[wst.stageIndex + 1u].title
                                        : "Finish";
            snprintf(leftBuf, sizeof(leftBuf), "Stage Clear - Next: %s", nextTitle);
            snprintf(repBuf, sizeof(repBuf), "%u/%u",
                     static_cast<unsigned>(wst.stageIndex + 1u), static_cast<unsigned>(wst.stageCount));
            ratio = 1.0f;
            fillCol = cGold;
        }
        else
        {
            snprintf(leftBuf, sizeof(leftBuf), "%u/%u %s",
                     static_cast<unsigned>(wst.stageIndex + 1u), static_cast<unsigned>(wst.stageCount),
                     cur->title != NULL ? cur->title : "Warm-Up");
            u32 remFrames = (cur->targetFrames > wst.stageElapsedFrames)
                                ? (cur->targetFrames - wst.stageElapsedFrames)
                                : 0u;
            u32 remSec = (remFrames + 59u) / 60u;
            snprintf(repBuf, sizeof(repBuf), "%u/%u",
                     static_cast<unsigned>(wst.stageRepsDone), static_cast<unsigned>(cur->targetReps));
            snprintf(timeBuf, sizeof(timeBuf), "%u:%02u",
                     static_cast<unsigned>(remSec / 60u), static_cast<unsigned>(remSec % 60u));
            if (cur->targetReps > 0u)
            {
                ratio = i2f(wst.stageRepsDone) / i2f(cur->targetReps);
            }
            else if (cur->targetFrames > 0u)
            {
                ratio = i2f(wst.stageElapsedFrames) / i2f(cur->targetFrames);
            }
            ratio = math::clampf(ratio, 0.0f, 1.0f);
        }

        // Pass 1: smoked plate + slim monochrome progress trough + bold signal fill (zero interleaved text).
        drawSmokedPlate(x0, y0, w, h, ui::style::scaleAlpha(0x10101090u, alpha));
        float barX = x0 + padX;
        float barY = ui::style::snapPx(y0 + h - 7.0f);
        float barW = w - 2.0f * padX;
        float barH = 3.0f;
        gfx::fillRect(barX, barY, barW, barH, ui::style::scaleAlpha(0x1C1C1CB8u, alpha));
        float fw = ui::style::snapPx(barW * ratio);
        if (fw >= 2.0f)
        {
            gfx::fillRect(barX, barY, fw, barH, ui::style::scaleAlpha(fillCol, alpha));
        }

        // Pass 2: left title + separated crisp white rep counter & muted countdown timer.
        const float txtCap = 8.5f;
        const float sc = ui::style::scaleForCap(txtCap);
        float repW = gfx::textTabularWidth(repBuf, sc);
        float timeW = timeBuf[0] != '\0' ? gfx::textTabularWidth(timeBuf, sc) : 0.0f;
        float gapW = timeBuf[0] != '\0' ? (8.0f * xs) : 0.0f;
        float rightTotalW = repW + gapW + timeW;
        float leftMaxW = w - 2.0f * padX - rightTotalW - 8.0f * xs;
        if (leftMaxW > 20.0f)
        {
            clipTextToWidth(leftBuf, sc, leftMaxW);
        }
        float ty = ui::style::textYForCap(y0 + 5.5f, sc);
        gfx::Rgba leftCol = ui::style::scaleAlpha(wst.phase == kWarmupAdvancing ? cGold : 0xF4F4F4FFu, alpha);
        gfx::Rgba repCol = ui::style::scaleAlpha(0xF6F6F6FFu, alpha);
        gfx::Rgba timeCol = ui::style::scaleAlpha(0xB4B4B4FFu, alpha);
        gfx::Rgba shCol = ui::style::scaleAlpha(0x000000D4u, alpha);
        gfx::text(x0 + padX + xs, ty + 1.0f, leftBuf, shCol, sc);
        gfx::text(x0 + padX, ty, leftBuf, leftCol, sc);
        float repX = x0 + w - padX - rightTotalW;
        gfx::textTabular(repX + xs, ty + 1.0f, repBuf, shCol, sc, sc);
        gfx::textTabular(repX, ty, repBuf, repCol, sc, sc);
        if (timeBuf[0] != '\0')
        {
            float timeX = x0 + w - padX - timeW;
            gfx::textTabular(timeX + xs, ty + 1.0f, timeBuf, shCol, sc, sc);
            gfx::textTabular(timeX, ty, timeBuf, timeCol, sc, sc);
        }
#if TM_TEST_TELEMETRY
        net->debug.warmupDrawCount++;
#endif
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    bool labAidsWantsCpuPreempt()
    {
        if (s_net == NULL || !game::matchState().training)
        {
            return false;
        }
        const main::Settings& s = main::settings();
        return s.cpu.options.control == cpu::kControlLab
               && s.inputViewerOpts.threatTrigger != main::kThreatTrigOff;
    }

    bool labAidsCpuStep(const cpu::Owner& who, const cpu::View& v, Fighter* f, cpu::Frame& out, u32)
    {
        LabAidsNet* net = s_net;
        if (net == NULL || !who.cpu || who.sub || f == NULL || !labAidsWantsCpuPreempt()
            || who.playerNo < 0 || who.playerNo >= game::kMaxFighters)
        {
            return false;
        }
        const int slot = who.playerNo;
        // If Brain preempted us on a prior frame (hit/counter/delay/recording/cue)
        // or the match paused/reloaded, drop any stale burst or pending reaction.
        const s32 now = game::trackerFrame();
        if (net->cpuFollowLastFrame[slot] != now - 1)
        {
            net->cpuFollowFrames[slot] = 0u;
            net->cpuFollowAction[slot] = kTrigActNone;
            net->trigState[slot].pendingAction = kTrigActNone;
            net->trigState[slot].delayLeft = 0u;
        }
        net->cpuFollowLastFrame[slot] = now;

        // Never hijack hitstun, hitlag, guard/shieldstun, grab, clatter, knockdown/tech, ledge, or offstage recovery.
        if (threatCpuShouldYield(v.status, v.air, v.damageHitlag, v.hitstun, v.shieldStun))
        {
            net->cpuFollowFrames[slot] = 0u;
            net->cpuFollowAction[slot] = kTrigActNone;
            net->trigState[slot].pendingAction = kTrigActNone;
            net->trigState[slot].delayLeft = 0u;
            return false;
        }

        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        int cIdx = -1;
        for (int i = 0; i < n; i++)
        {
            if (refs[i].fighter == f)
            {
                cIdx = i;
                break;
            }
        }
        if (cIdx < 0)
        {
            return false;
        }
        game::FighterState cfs;
        if (!game::readState(refs[cIdx], cfs))
        {
            return false;
        }
        if (net->geomValid != 0u && net->cachedGeom.floor.valid
            && (cfs.x < net->cachedGeom.floor.leftX + 2.0f || cfs.x > net->cachedGeom.floor.rightX - 2.0f))
        {
            net->cpuFollowFrames[slot] = 0u;
            net->cpuFollowAction[slot] = kTrigActNone;
            return false;
        }

        // Complete active short multi-frame execution bursts (Burst Dash -> Attack, Jump -> Up-Air).
        if (net->cpuFollowFrames[slot] > 0u)
        {
            net->cpuFollowFrames[slot]--;
            out.buttons = 0u;
            out.x = 0.0f;
            out.y = 0.0f;
            u8 act = net->cpuFollowAction[slot];
            if (act == kTrigActBurstApproach || act == kTrigActCoverLedgeRoll)
            {
                out.x = net->cpuFollowToward[slot];
                if (net->cpuFollowFrames[slot] <= 1u)
                {
                    out.buttons = cpu::button::kAttack;
                }
            }
            else if (act == kTrigActAntiAir || act == kTrigActCoverLedgeJump)
            {
                threatStepJumpFollowUp(net->cpuFollowFrames[slot], net->cpuFollowAction[slot],
                                       net->cpuFollowToward[slot], v.air, v.status,
                                       out.x, out.y, out.buttons, cpu::button::kAttack);
            }
            return true;
        }

        // Never initiate a grounded proximity trigger while CPU is airborne.
        if (v.air)
        {
            return false;
        }

        // Target the nearest valid human fighter (4-fighter ready).
        int hIdx = -1;
        float bestDist = 1.0e9f;
        game::FighterState hfs;
        memset(&hfs, 0, sizeof(hfs));
        for (int i = 0; i < n; i++)
        {
            if (refs[i].cpu)
            {
                continue;
            }
            game::FighterState cand;
            if (!game::readState(refs[i], cand) || isFighterOutOfPlay(cand.status))
            {
                continue;
            }
            float d = math::absf(cand.x - cfs.x) + math::absf(cand.y - cfs.y);
            if (d < bestDist)
            {
                bestDist = d;
                hIdx = i;
                hfs = cand;
            }
        }
        if (hIdx < 0)
        {
            return false;
        }

        ThreatTriggerConfig cfg;
        threatTriggerDefaultConfig(cfg);
        cfg.preset = main::settings().inputViewerOpts.threatTrigger;

        ThreatTriggerInput in;
        memset(&in, 0, sizeof(in));
        if (!readFighterThreatPhysics(refs[cIdx], cfs, in.cpuPhys))
        {
            return false;
        }
        const float sampleOffY = (cfg.preset == kTrigLedgeTrap || cfg.preset == kTrigAntiAirJump)
                                     ? 0.0f
                                     : math::clampf(in.cpuPhys.bodyHeight * 0.45f, 3.5f, 7.0f);
        in.playerX = hfs.x;
        in.playerY = hfs.y + sampleOffY;
        in.playerVy = hfs.vy;
        in.playerAirborne = isFighterAirborne(hfs.status) ? 1u : 0u;
        in.playerLedgeCue = classifyLedgeCue(hfs.status);
        in.playerOnLedge = (in.playerLedgeCue == kLedgeCueHanging) ? 1u : 0u;
        in.playerOutOfPlay = isFighterOutOfPlay(hfs.status) ? 1u : 0u;
        in.cpuCanAct = cpu::canAct(v) ? 1u : 0u;
        in.cpuOutOfPlay = isFighterOutOfPlay(cfs.status) ? 1u : 0u;

        if (net->geomValid != 0u && net->cachedGeom.hasLedges)
        {
            float dL = math::absf(hfs.x - net->cachedGeom.leftLedge.x);
            float dR = math::absf(hfs.x - net->cachedGeom.rightLedge.x);
            bool useLeft = (dL <= dR);
            in.hasLedge = 1u;
            in.ledgeX = useLeft ? net->cachedGeom.leftLedge.x : net->cachedGeom.rightLedge.x;
            in.ledgeY = useLeft ? net->cachedGeom.leftLedge.y : net->cachedGeom.rightLedge.y;
            in.ledgeDir = useLeft ? 1.0f : -1.0f;
        }

        ThreatTriggerOutput trigOut;
        threatTriggerStep(net->trigState[slot], cfg, in, trigOut);
#if TM_TEST_TELEMETRY
        net->debug.activeZone = trigOut.activeZone;
        syncLabAidsDebug(*net);
#endif
        if (trigOut.fired == 0u)
        {
            return false;
        }

        out.buttons = 0u;
        out.x = trigOut.stickX;
        out.y = trigOut.stickY;
        float toward = (trigOut.aimX >= in.cpuPhys.x) ? 1.0f : -1.0f;
        net->cpuFollowToward[slot] = toward;
        net->cpuFollowAction[slot] = trigOut.action;

        if (trigOut.action == kTrigActBurstApproach || trigOut.action == kTrigActCoverLedgeRoll)
        {
            // Dash first for 4f, then press Attack so burst dash travels forward cleanly.
            out.x = toward;
            out.y = 0.0f;
            out.buttons = 0u;
            net->cpuFollowFrames[slot] = 5u;
        }
        else if (trigOut.action == kTrigActAntiAir || trigOut.action == kTrigActCoverLedgeJump)
        {
            // Start jump first, then press Up-Air once airborne.
            out.x = toward * 0.50f;
            out.y = 0.0f;
            out.buttons = cpu::button::kJump;
            net->cpuFollowFrames[slot] = kCpuFollowMaxFrames;
        }
        else
        {
            u32 btn = 0u;
            if ((trigOut.buttons & kTrigBtnAttack) != 0u) btn |= cpu::button::kAttack;
            if ((trigOut.buttons & kTrigBtnSpecial) != 0u) btn |= cpu::button::kSpecial;
            if ((trigOut.buttons & kTrigBtnJump) != 0u) btn |= cpu::button::kJump;
            if ((trigOut.buttons & kTrigBtnGuard) != 0u) btn |= cpu::button::kGuard;
            if ((trigOut.buttons & kTrigBtnGrab) != 0u) btn |= (cpu::button::kAttack | cpu::button::kGuard);
            out.buttons = btn;
            net->cpuFollowFrames[slot] = 0u;
        }
        return true;
    }

    const WarmupPlaylistState& labAidsWarmupState()
    {
        return s_netBuf.warmup;
    }

    void labAidsWarmupStartPreset(u8 presetId)
    {
        if (s_net == NULL)
        {
            return;
        }
        warmupMechIsolateEnter(s_net->warmupMechIso, main::settings());
        warmupStartPreset(s_net->warmup, presetId);
        s_net->warmupCompleteTimer = 0u;
        s_net->ledgeRecentFrames = 0u;
        s_net->prevHmnStatusValid = 0u;
        s_net->prevHmnDamageValid = 0u;
        s_net->prevCpuDamageValid = 0u;
        s_net->prevHmnPs = 0u;
#if TM_TEST_TELEMETRY
        syncLabAidsDebug(*s_net);
#endif
    }

    void labAidsWarmupSkipStage()
    {
        if (s_net == NULL)
        {
            return;
        }
        warmupSkipStage(s_net->warmup);
        if (s_net->warmup.playlistFinishedThisFrame != 0u)
        {
            warmupMechIsolateExit(s_net->warmupMechIso, main::settings());
            s_net->warmupCompleteTimer = kWarmupCompleteHold;
        }
#if TM_TEST_TELEMETRY
        syncLabAidsDebug(*s_net);
#endif
    }

    void labAidsWarmupStop()
    {
        if (s_net == NULL)
        {
            return;
        }
        warmupMechIsolateExit(s_net->warmupMechIso, main::settings());
        warmupReset(s_net->warmup);
        s_net->warmupCompleteTimer = 0u;
#if TM_TEST_TELEMETRY
        syncLabAidsDebug(*s_net);
#endif
    }

    void labAidsDiscardMechIso()
    {
        if (s_net != NULL)
        {
            warmupMechIsolateDiscard(s_net->warmupMechIso);
            warmupReset(s_net->warmup);
            s_net->warmupCompleteTimer = 0u;
#if TM_TEST_TELEMETRY
            syncLabAidsDebug(*s_net);
#endif
        }
    }

    void labAidsNotifyTechRep(u8 warmupEv, bool passed)
    {
        if (s_net == NULL)
        {
            return;
        }
        if (s_net->warmup.phase != kWarmupRunning)
        {
            return;
        }
        const WarmupStageDef* cur = warmupCurrentStage(s_net->warmup);
        if (cur == NULL || !warmupStageMatchesEvent(*cur, warmupEv))
        {
            return;
        }
        u8 prevPhase = s_net->warmup.phase;
        warmupRecordRep(s_net->warmup, passed);
        autoFadeNotifyRep(passed);
        if (prevPhase == kWarmupRunning && s_net->warmup.phase == kWarmupAdvancing)
        {
            if (autoFadeCurrentFlags().playCue)
            {
                game::playDrillSuccessCue(main::settings().controls.drillSuccessSound);
            }
        }
        else if (s_net->warmup.playlistFinishedThisFrame != 0u)
        {
            warmupMechIsolateExit(s_net->warmupMechIso, main::settings());
            s_net->warmupCompleteTimer = kWarmupCompleteHold;
            if (autoFadeCurrentFlags().playCue)
            {
                game::playDrillSuccessCue(main::settings().controls.drillSuccessSound);
            }
        }
#if TM_TEST_TELEMETRY
        syncLabAidsDebug(*s_net);
#endif
    }
}
}
