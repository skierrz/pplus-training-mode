#include "extra/ledge_pocket_draw.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <ft/fighter.h>
#include <so/ground/so_ground_module_impl.h>
#include <so/so_module_accesser.h>

#include "extra/drill_practice_driver.h"
#include "extra/hud_draw.h"
#include "extra/stage_geom.h"
#include "main/display/display.h"
#include "main/game/body.h"
#include "main/game/fighters.h"
#include "main/game/tracker.h"
#include "main/gfx/draw.h"
#include "main/lab.h"
#include "main/settings.h"
#include "main/ui/state_colors.h"
#include "shared/game/mem.h"

namespace tm {
namespace extra {
    namespace {
        enum {
            kCollCliffBoxOffset = 0x3C // grCollStatus cliff-hang floats (0x801357F0)
        };

        static bool readFighterCliffParams(Fighter* fighter, CliffHangParams& out)
        {
            const soModuleEnumeration* m = game::fighterModules(fighter);
            if (m == NULL || !game::isRam(m->m_groundModule))
            {
                return false;
            }
            grCollStatus* cs = m->m_groundModule->getCollStatus(0);
            if (!game::isRam(cs))
            {
                return false;
            }
            const float* f = reinterpret_cast<const float*>(reinterpret_cast<u32>(cs) + kCollCliffBoxOffset);
            out.offX = f[0];
            out.offY = f[1];
            out.width = f[2];
            out.height = f[3];
            out.back = f[4];
            return true;
        }

        static void drawRectOutline(const LedgeRect2D& r, gfx::Rgba col)
        {
            emitLine3d(r.minX, r.maxY, r.maxX, r.maxY, col);
            emitLine3d(r.minX, r.minY, r.maxX, r.minY, col);
            emitLine3d(r.minX, r.minY, r.minX, r.maxY, col);
            emitLine3d(r.maxX, r.minY, r.maxX, r.maxY, col);
        }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        static bool computeLiveLedgePocket(const CliffHangParams& pocketParams, LedgePocketGeom& pocket)
        {
            StageGeometry geom;
            liveGeometry(geom, false, false);
            return computeLedgePocketGeom(geom, pocketParams, pocket);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif
    }

    void ledgePocketDraw3d(const game::MatchState& match)
    {
        u8 who = main::settings().stageOptions.ledgeGrabBox;
        if (who == 0u || !match.running || match.paused || lab::menuOpen())
        {
            return;
        }

        const bool cpuStandby = drillPracticeCpuInStandby();
        CliffHangParams pocketParams = {-4.0f, 9.0f, 10.0f, 10.0f, 0.0f};
        bool havePocketParams = false;

        struct DrawnFighter {
            FighterCliffBoxes boxes;
            bool isCpu;
        };
        DrawnFighter drawn[game::kMaxFighters];
        int drawnCount = 0;

        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const game::Tracked* t = game::tracked(i);
            if (t == NULL || !t->used || t->partner)
            {
                continue;
            }
            if (t->cpu && cpuStandby)
            {
                continue;
            }
            u8 bit = t->cpu ? static_cast<u8>(display::kWhoCpu) : static_cast<u8>(display::kWhoHuman);
            if ((who & bit) == 0u)
            {
                continue;
            }
            if (game::outOfPlay(t->cur.status, true))
            {
                continue;
            }
            CliffHangParams cp;
            if (!readFighterCliffParams(t->fighter, cp))
            {
                continue;
            }
            if (!havePocketParams || !t->cpu)
            {
                pocketParams = cp;
                havePocketParams = true;
            }
            game::Body body;
            if (!game::readBody(t->fighter, body))
            {
                continue;
            }
            if (drawnCount < game::kMaxFighters)
            {
                const soModuleEnumeration* fm = game::fighterModules(t->fighter);
                float lr = fm != NULL ? fighterFacing(fm) : 1.0f;
                computeFighterCliffBoxes(body.x, body.y, lr, cp, drawn[drawnCount].boxes);
                drawn[drawnCount].isCpu = t->cpu;
                drawnCount++;
            }
        }

        LedgePocketGeom pocket;
        bool hasPocket = computeLiveLedgePocket(pocketParams, pocket);
        if (!hasPocket && drawnCount == 0)
        {
            return;
        }
        if (beginWorld3dPass() == NULL)
        {
            return;
        }

        // Count quads & lines upfront for single batched GX draws.
        int quadCount = hasPocket ? 2 : 0;
        int lineCount = hasPocket ? 12 : 0; // 4 outline + 2 crosshair per ledge
        for (int i = 0; i < drawnCount; i++)
        {
            if (drawn[i].boxes.hasForward)
            {
                quadCount++;
                lineCount += 4;
            }
            if (drawn[i].boxes.hasReverse)
            {
                quadCount++;
                lineCount += 4;
            }
        }

        const u8 cbMode = ui::activeColorblindMode();
        static const gfx::Rgba kLedge3dEdge[main::kColorblindCount][4] = {
            // {Pocket, P1, CPU, Reverse}
            {0x4CE6F0ECu, 0x4CE688F0u, 0xFFB848F0u, 0xC89EFFECu}, // Off
            {0xC4FFFFECu, 0x33C4FFF0u, 0xFFE044F0u, 0xE82A74ECu}, // Deuteran
            {0xDCFFFFECu, 0x20C4FFF0u, 0xFFF05AF0u, 0xE07418ECu}, // Protan
            {0xF4FAFFECu, 0x14E6DCF0u, 0xFF8C3CF0u, 0xA80C1CECu}  // Tritan
        };
        const gfx::Rgba* epal = kLedge3dEdge[ui::clampColorblindMode(cbMode)];
        const gfx::Rgba kPocketEdge = epal[0];
        const gfx::Rgba kPocketTop = cbMode == main::kColorblindOff ? 0x22B8CC44u : ((epal[0] & 0xFFFFFF00u) | 0x38u);
        const gfx::Rgba kPocketBot = cbMode == main::kColorblindOff ? 0x0C485888u : ((epal[0] & 0xFFFFFF00u) | 0x64u);
        const gfx::Rgba kLipCol = 0xFFFFFFFFu;
        const gfx::Rgba kHmnEdge = epal[1];
        const gfx::Rgba kHmnFill = (epal[1] & 0xFFFFFF00u) | 0x38u;
        const gfx::Rgba kCpuEdge = epal[2];
        const gfx::Rgba kCpuFill = (epal[2] & 0xFFFFFF00u) | 0x38u;
        const gfx::Rgba kRevEdge = epal[3];
        const gfx::Rgba kRevFill = (epal[3] & 0xFFFFFF00u) | 0x38u;

        if (quadCount > 0)
        {
            GXBegin(GX_QUADS, GX_VTXFMT1, static_cast<u16>(quadCount * 4));
            if (hasPocket)
            {
                for (int s = 0; s < 2; s++)
                {
                    const LedgeRect2D& r = pocket.sides[s].snapBox;
                    emitQuad3d(r.minX, r.maxX, r.maxY, r.minY, kPocketTop, kPocketBot);
                }
            }
            for (int i = 0; i < drawnCount; i++)
            {
                const gfx::Rgba fill = drawn[i].isCpu ? kCpuFill : kHmnFill;
                if (drawn[i].boxes.hasForward)
                {
                    const LedgeRect2D& r = drawn[i].boxes.forward;
                    emitQuad3d(r.minX, r.maxX, r.maxY, r.minY, fill, fill);
                }
                if (drawn[i].boxes.hasReverse)
                {
                    const LedgeRect2D& r = drawn[i].boxes.reverse;
                    emitQuad3d(r.minX, r.maxX, r.maxY, r.minY, kRevFill, kRevFill);
                }
            }
            GXEnd();
        }

        if (lineCount > 0)
        {
            gfx::lineBegin(GX_LINES, static_cast<u16>(lineCount * 2), 14);
            if (hasPocket)
            {
                for (int s = 0; s < 2; s++)
                {
                    const LedgePocketSide& d = pocket.sides[s];
                    drawRectOutline(d.snapBox, kPocketEdge);
                    emitLine3d(d.lipX - 2.0f, d.lipY, d.lipX + 2.0f, d.lipY, kLipCol);
                    emitLine3d(d.lipX, d.lipY - 2.0f, d.lipX, d.lipY + 2.0f, kLipCol);
                }
            }
            for (int i = 0; i < drawnCount; i++)
            {
                const gfx::Rgba edge = drawn[i].isCpu ? kCpuEdge : kHmnEdge;
                if (drawn[i].boxes.hasForward)
                {
                    drawRectOutline(drawn[i].boxes.forward, edge);
                }
                if (drawn[i].boxes.hasReverse)
                {
                    drawRectOutline(drawn[i].boxes.reverse, kRevEdge);
                }
            }
            GXEnd();
        }

        endWorld3dPass();
    }
}
}
