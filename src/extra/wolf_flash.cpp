#include "extra/wolf_flash.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <so/work/so_work_manage_module_impl.h>
#include <string.h>

#include "extra/drill_frame_snapshot.h"
#include "extra/drill_practice_driver.h"
#include "extra/hud_draw.h"
#include "extra/net_alloc.h"
#include "extra/wolf_flash_core.h"
#include "main/game/fighters.h"
#include "main/game/match.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
#if TM_TEST_TELEMETRY
        enum {
            kDebugMagic = 0x544D5746u, // "TMWF"
            kDebugVersion = 1u
        };

        struct WolfFlashDebugBlock {
            u32 magic;            // 0x00 "TMWF"
            u32 version;          // 0x04
            u32 frame;            // 0x08
            u8 mode;              // 0x0C
            u8 activeWolves;      // 0x0D
            u8 lastAngle;         // 0x0E
            u8 lastPhase;         // 0x0F
            u32 drawCalls;        // 0x10
            u32 flashesCompleted; // 0x14
            u32 sweetHits;        // 0x18
            float lastStartX;     // 0x1C
            float lastStartY;     // 0x20
            float lastEndX;       // 0x24
            float lastEndY;       // 0x28
            float lastDx;         // 0x2C
            float lastDy;         // 0x30
        };
#endif

        struct WolfFlashNet {
            WolfFlashSlot slots[game::kMaxFighters];
#if TM_TEST_TELEMETRY
            WolfFlashDebugBlock debug;
#endif
        };

        WolfFlashNet* s_net = NULL;
        s32 s_prevFrame = -1;

        void resetAll()
        {
            if (s_net == NULL)
            {
                return;
            }
            for (int i = 0; i < game::kMaxFighters; i++)
            {
                wolfFlashResetSlot(s_net->slots[i]);
            }
        }

        bool findClosestOpponent(const ExtraFrameSnapshot& snap, int selfPlayerNo, float sx, float sy,
                                 float& outX, float& outY)
        {
            bool found = false;
            float bestD2 = 1.0e12f;
            const bool cpuStandby = drillPracticeCpuInStandby();
            for (int i = 0; i < game::kMaxTracked; i++)
            {
                const ExtraSlotSnap& o = snap.slots[i];
                if (!o.valid || !o.hasBody || o.outOfPlay != 0 || o.tracked->partner
                    || (cpuStandby && o.tracked->cpu) || o.tracked->playerNo == selfPlayerNo)
                {
                    continue;
                }
                float dx = o.body.x - sx;
                float dy = o.body.y - sy;
                float d2 = dx * dx + dy * dy;
                if (d2 < bestD2)
                {
                    bestD2 = d2;
                    outX = o.body.x;
                    outY = o.body.y;
                    found = true;
                }
            }
            return found;
        }

        void drawRing3d(float cx, float cy, float r, gfx::Rgba col, u8 width)
        {
            gfx::lineBegin(GX_LINESTRIP, 17, width);
            for (int i = 0; i <= 16; i++)
            {
                float ux, uy;
                unitPoint16(i & 15, ux, uy);
                gfx::vertex(cx + ux * r, cy + uy * r, col);
            }
            GXEnd();
        }

        void drawCross3d(float cx, float cy, float arm, gfx::Rgba col, u8 width)
        {
            gfx::lineBegin(GX_LINES, 4, width);
            emitLine3d(cx - arm, cy, cx + arm, cy, col);
            emitLine3d(cx, cy - arm, cx, cy + arm, col);
            GXEnd();
        }

        void drawRayPreview(const WolfFlashRay& ray, bool selected, bool inSideB, bool hasOpp,
                            float oppX, float oppY)
        {
            if (!selected)
            {
                gfx::Rgba dimLine = inSideB ? 0x7DD3FC54u : 0x7DD3FC34u;
                gfx::Rgba dimRing = inSideB ? 0x7DD3FC48u : 0x7DD3FC2Cu;
                gfx::lineBegin(GX_LINES, 2, 8);
                emitLine3d(ray.originX, ray.originY, ray.sweetX, ray.sweetY, dimLine);
                GXEnd();
                drawRing3d(ray.sweetX, ray.sweetY, ray.sweetR, dimRing, 8);
                return;
            }

            bool overlap = hasOpp && wolfFlashOverlapsTarget(ray, oppX, oppY);
            gfx::Rgba beamCol = inSideB ? 0x38E8FFE8u : 0x38E8FF94u;
            gfx::Rgba ringCol = overlap ? (inSideB ? 0x3CE890F4u : 0x3CE890C0u)
                                        : (inSideB ? 0xFACC15E8u : 0xFACC1598u);
            u8 beamW = inSideB ? 16 : 11;
            u8 ringW = inSideB ? 18 : 13;

            // Main trajectory beam + 2 shorten checkpoint ticks (~33% and ~65%).
            const float tickHalf = inSideB ? 2.2f : 1.6f;
            gfx::lineBegin(GX_LINES, 6, beamW);
            emitLine3d(ray.originX, ray.originY, ray.sweetX, ray.sweetY, beamCol);
            emitLine3d(ray.tick1X - ray.perpX * tickHalf, ray.tick1Y - ray.perpY * tickHalf,
                       ray.tick1X + ray.perpX * tickHalf, ray.tick1Y + ray.perpY * tickHalf, beamCol);
            emitLine3d(ray.tick2X - ray.perpX * tickHalf, ray.tick2Y - ray.perpY * tickHalf,
                       ray.tick2X + ray.perpX * tickHalf, ray.tick2Y + ray.perpY * tickHalf, beamCol);
            GXEnd();

            drawRing3d(ray.sweetX, ray.sweetY, ray.sweetR, ringCol, ringW);
            drawCross3d(ray.sweetX, ray.sweetY, 1.5f, ringCol, 10);
        }

        void drawResultGhost(const WolfFlashGhost& g)
        {
            if (!g.active || g.framesLeft == 0)
            {
                return;
            }
            float a = 1.0f;
            if (g.framesLeft < kWolfGhostFadeFrames)
            {
                a = i2f(g.framesLeft) * (1.0f / static_cast<float>(kWolfGhostFadeFrames));
            }
            gfx::Rgba ringBase = g.hitConnected ? 0x3CE890F4u : 0xF59E0BE8u;
            gfx::Rgba pathBase = g.hitConnected ? 0x3CE89098u : 0x38E8FF88u;
            gfx::Rgba ringCol = ui::style::scaleAlpha(ringBase, a);
            gfx::Rgba pathCol = ui::style::scaleAlpha(pathBase, a);

            gfx::lineBegin(GX_LINES, 2, 12);
            emitLine3d(g.startX, g.startY, g.sweetX, g.sweetY, pathCol);
            GXEnd();
            drawRing3d(g.sweetX, g.sweetY, g.sweetR, ringCol, 18);
            drawCross3d(g.sweetX, g.sweetY, 1.8f, ringCol, 12);

            if (!g.hitConnected && g.hasOppDelta)
            {
                gfx::Rgba deltaCol = ui::style::scaleAlpha(0xFF6B6BE8u, a);
                gfx::lineBegin(GX_LINES, 2, 12);
                emitLine3d(g.sweetX, g.sweetY, g.oppX, g.oppY, deltaCol);
                GXEnd();
                drawCross3d(g.oppX, g.oppY, 1.5f, deltaCol, 10);
            }
        }
    }

    void wolfFlashReset()
    {
        s_prevFrame = -1;
        resetAll();
    }

    void wolfFlashAttach()
    {
        freeNetPtr(s_net);
        s_net = allocNetArray<WolfFlashNet>(1);
        s_prevFrame = -1;
        if (s_net == NULL)
        {
            return;
        }
#if TM_TEST_TELEMETRY
        s_net->debug.magic = kDebugMagic;
        s_net->debug.version = kDebugVersion;
        s_net->debug.lastAngle = kWolfAngleNeutral;
#endif
        resetAll();
#if TM_TEST_TELEMETRY
        TM_LOG("wolf_flash: debug block at %08x\n", &s_net->debug);
#endif
    }

    void wolfFlashDetach()
    {
        s_prevFrame = -1;
        freeNetPtr(s_net);
    }

    void wolfFlashFrame()
    {
        WolfFlashNet* const net = s_net;
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL || net == NULL)
        {
            return;
        }
        const game::MatchState& match = game::matchState();
        u8 mode = main::settings().stageOptions.wolfFlashGuide;
        s32 f = snap->frame;
#if TM_TEST_TELEMETRY
        net->debug.frame = static_cast<u32>(f >= 0 ? f : 0);
        net->debug.mode = mode;
#endif
        if (!match.running || mode == main::kWolfFlashOff)
        {
            s_prevFrame = -1;
            resetAll();
            return;
        }
        if (match.paused)
        {
            return;
        }
        if (s_prevFrame >= 0)
        {
            if (f < s_prevFrame)
            {
                resetAll();
            }
            else if (f == s_prevFrame)
            {
                return;
            }
        }
        s_prevFrame = f;

        u8 wolves = 0;
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || ss.tracked->partner || (cpuStandby && ss.tracked->cpu) || ss.ftKind != kWolfFtKind)
            {
                continue;
            }
            int p = ss.tracked->playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            wolves++;

            WolfFlashFrameInput in;
            memset(&in, 0, sizeof(in));
            in.valid = ss.hasBody;
            in.outOfPlay = ss.outOfPlay != 0;
            in.status = static_cast<s16>(ss.tracked->cur.status);
            in.x = ss.body.x;
            in.y = ss.body.y;
            in.lrSign = ss.lrSign;
            in.stickY = ss.body.stickY;
            if (in.status == kWolfFlashStatus && ss.work != NULL)
            {
                in.phase = ss.work->getInt(kWolfRaIntPhase);
                if (in.phase == 1)
                {
                    in.mulX = ss.work->getFloat(kWolfRaFloatMulX);
                    in.mulY = ss.work->getFloat(kWolfRaFloatMulY);
                }
                in.sweetHit = ss.work->isFlag(kWolfRaBitSweetHit) != 0;
            }
            in.hasOpp = findClosestOpponent(*snap, p, in.x, in.y, in.oppX, in.oppY);

            WolfFlashSlot& slot = net->slots[p];
            bool completed = stepWolfFlashSlot(slot, in);
#if TM_TEST_TELEMETRY
            if (in.status == kWolfFlashStatus)
            {
                net->debug.lastAngle = slot.angle;
                net->debug.lastPhase = slot.lastPhase;
            }
            if (completed)
            {
                net->debug.flashesCompleted++;
                if (slot.ghost.hitConnected)
                {
                    net->debug.sweetHits++;
                }
                net->debug.lastStartX = slot.dashStartX;
                net->debug.lastStartY = slot.dashStartY;
                net->debug.lastEndX = slot.lastEndX;
                net->debug.lastEndY = slot.lastEndY;
                net->debug.lastDx = slot.lastDx;
                net->debug.lastDy = slot.lastDy;
            }
#else
            (void)completed;
#endif
        }
#if TM_TEST_TELEMETRY
        net->debug.activeWolves = wolves;
#endif
    }

    void wolfFlashDraw3d(const game::MatchState& match)
    {
        WolfFlashNet* const net = s_net;
        u8 mode = main::settings().stageOptions.wolfFlashGuide;
        if (net == NULL || !match.running || match.paused || lab::menuOpen() || mode == main::kWolfFlashOff)
        {
            return;
        }
        const ExtraFrameSnapshot* snap = extraFrameSnapshot();
        if (snap == NULL)
        {
            return;
        }

        bool begun = false;
        const bool cpuStandby = drillPracticeCpuInStandby();
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const ExtraSlotSnap& ss = snap->slots[i];
            if (!ss.valid || !ss.hasBody || ss.outOfPlay != 0 || ss.tracked->partner
                || (cpuStandby && ss.tracked->cpu) || ss.ftKind != kWolfFtKind)
            {
                continue;
            }
            int p = ss.tracked->playerNo;
            if (p < 0 || p >= game::kMaxFighters)
            {
                continue;
            }
            const WolfFlashSlot& slot = net->slots[p];
            bool inFlash = ss.tracked->cur.status == kWolfFlashStatus;
            bool showActive = inFlash && slot.lastPhase < 2;
            bool showAim = !inFlash && mode == main::kWolfFlashAlways;
            if (!slot.ghost.active && !showActive && !showAim)
            {
                continue;
            }
            if (!begun)
            {
                if (beginWorld3dPass() == NULL)
                {
                    return;
                }
                begun = true;
            }
            if (slot.ghost.active)
            {
                drawResultGhost(slot.ghost);
            }
            if (!showActive && !showAim)
            {
                continue;
            }

            float ox = 0.0f, oy = 0.0f;
            bool hasOpp = findClosestOpponent(*snap, p, ss.body.x, ss.body.y, ox, oy);
            float originX = (showActive && slot.dashStarted) ? slot.dashStartX : ss.body.x;
            float originY = (showActive && slot.dashStarted) ? slot.dashStartY : ss.body.y;
            u8 selAngle = (showActive && slot.dashStarted) ? slot.angle : wolfFlashSelectAngle(ss.body.stickY);

            // Draw the 2 dim unselected angle rays first, then the active highlighted ray on top.
            for (u8 a = 0; a < kWolfAngleCount; a++)
            {
                if (a == selAngle)
                {
                    continue;
                }
                WolfFlashRay ray;
                computeWolfFlashRay(originX, originY, ss.lrSign, a, ray);
                drawRayPreview(ray, false, showActive, hasOpp, ox, oy);
            }
            WolfFlashRay selRay;
            computeWolfFlashRay(originX, originY, ss.lrSign, selAngle, selRay);
            drawRayPreview(selRay, true, showActive, hasOpp, ox, oy);
        }

        if (begun)
        {
            endWorld3dPass();
#if TM_TEST_TELEMETRY
            net->debug.drawCalls++;
#endif
        }
    }
}
}
