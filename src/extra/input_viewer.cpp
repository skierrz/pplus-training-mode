#include "extra/input_viewer.h"

#include <GX/GXGeometry.h>
#include <GX/GXTypes.h>
#include <ft/ft_entry.h>
#include <ft/ft_entry_manager.h>
#include <ip/ip_padconfig.h>
#include <so/controller/so_controller_module_impl.h>
#include <so/so_module_accesser.h>
#include <string.h>

#include "extra/drill_practice_driver.h"
#include "extra/hud_draw.h"
#include "extra/input_history_core.h"
#include "extra/input_viewer_core.h"
#include "extra/net_alloc.h"
#include "main/cpu/driver.h"
#include "main/display/display.h"
#include "main/display/input_display.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/replay_takeover.h"
#include "main/gfx/draw.h"
#include "main/gfx/text.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/osd.h"
#include "main/ui/style.h"
#include "shared/game/mem.h"
#include "shared/game/scene.h"
#include "shared/log.h"
#include "shared/telemetry.h"

namespace tm {
namespace extra {
    namespace {
        enum {
#if TM_TEST_TELEMETRY
            kDebugMagic = 0x544D4956u, // "TMIV"
#endif
            kMaxCards = 2,
            kMaxQueuedLabels = 16,
            kStadiumPts = 14,
            kAiInputMain = 0x0C,
            kAiButtons = 0x0C,
            kAiStickX = 0x10,
            kAiStickY = 0x14,
            kAiTrigL = 0x20,
            kAiTrigR = 0x24
        };

        // Bare floating wireframe palette (zero outer card box; per-shape dark
        // halo + smoked interior hold contrast over bright skies and 480i CRTs).
        static const gfx::Rgba kColHalo = 0x05080EDCu;
        static const gfx::Rgba kColInterior = 0x080D14B0u;
        static const gfx::Rgba kColCrosshair = 0xDCE8F430u;
        static const gfx::Rgba kColCutout = 0x060C12FFu;
        static const gfx::Rgba kColWhite = 0xF4F8FCFFu;
        static const gfx::Rgba kColWhiteDim = 0xDCE8F4D8u;
        static const gfx::Rgba kColDpadIdle = 0xDCE8F4B8u;
        static const gfx::Rgba kColGreenA = 0x16E89CFFu;
        static const gfx::Rgba kColRedB = 0xF23636FFu;
        static const gfx::Rgba kColPurpleZ = 0xA86CF0FFu;
        static const gfx::Rgba kColYellowC = 0xFFE01AFFu;
        static const gfx::Rgba kColTrigAnalog = 0xE6F2FCE0u;
        static const gfx::Rgba kColTrigLightHist = 0x4E6074E0u;
        static const gfx::Rgba kColTrigTick = 0xDCE8F4B0u;
        static const gfx::Rgba kColStemWhite = 0xF4F8FC88u;
        static const gfx::Rgba kColStemYellow = 0xFFE01A88u;
        static const gfx::Rgba kColTagP1 = 0xFF424EFFu;
        static const gfx::Rgba kColTagCpu = 0x7CE6FFFFu;

        bool s_cardDim = false;
        u8 s_rowAlpha = 255u;

        gfx::Rgba cardCol(gfx::Rgba c)
        {
            u32 a = c & 0xFFu;
            if (s_rowAlpha < 255u)
            {
                a = (a * static_cast<u32>(s_rowAlpha)) >> 8;
            }
            if (s_cardDim)
            {
                a = (a * 82u) >> 8;
            }
            return (c & 0xFFFFFF00u) | a;
        }

        InputHistoryRing* s_hist = NULL;

#if TM_TEST_TELEMETRY
        struct InputViewerDebugBlock {
            u32 magic;             // 0x00 "TMIV"
            u32 cardsDrawn;        // 0x04
            u32 totalFramesDrawn;  // 0x08
            u32 lastButtons[2];    // 0x0C
            s8 lastStickX[2];      // 0x14
            s8 lastStickY[2];      // 0x16
            u8 lastLTrig[2];       // 0x18
            u8 lastRTrig[2];       // 0x1A
            u8 lastType[2];        // 0x1C
            u8 overrideType;       // 0x1E (0xFF = live pad)
            u8 pad;                // 0x1F
        };

        InputViewerDebugBlock* s_debug = NULL;
#endif

        struct QueuedLabel {
            float cx;
            float cy;
            const char* text;
            float cap;
            gfx::Rgba col;
            u8 shadow; // 0 = none, 1 = 1px drop shadow, 2 = 4-way dark outline
        };

        struct LabelBatch {
            QueuedLabel items[kMaxQueuedLabels];
            int count;

            void clear() { count = 0; }

            void push(float cx, float cy, const char* text, float cap, gfx::Rgba col, u8 shadow)
            {
                if (count < kMaxQueuedLabels && text != NULL && text[0] != '\0')
                {
                    QueuedLabel& q = items[count++];
                    q.cx = cx;
                    q.cy = cy;
                    q.text = text;
                    q.cap = cap;
                    q.col = col;
                    q.shadow = shadow;
                }
            }

            void flush(float xs) const
            {
                for (int i = 0; i < count; i++)
                {
                    const QueuedLabel& q = items[i];
                    float sc = ui::style::scaleForCap(q.cap);
                    float tw = gfx::textWidth(q.text, sc);
                    float dx = q.cx - tw * 0.5f;
                    float dy = ui::style::textYForCap(q.cy - q.cap * 0.5f, sc);
                    if (q.shadow == 2u)
                    {
                        const gfx::Rgba halo = cardCol(kColHalo);
                        gfx::text(dx - xs, dy, q.text, halo, sc, sc);
                        gfx::text(dx + xs, dy, q.text, halo, sc, sc);
                        gfx::text(dx, dy - 1.0f, q.text, halo, sc, sc);
                        gfx::text(dx, dy + 1.0f, q.text, halo, sc, sc);
                    }
                    else if (q.shadow != 0u)
                    {
                        gfx::text(dx + xs, dy + 1.0f, q.text, cardCol(kColHalo), sc, sc);
                    }
                    gfx::text(dx, dy, q.text, cardCol(q.col), sc, sc);
                }
            }
        };

        bool readFighterViewerPad(const game::FighterRef& ref, bool rawMode, display::ViewerPad& out)
        {
            memset(&out, 0, sizeof(out));
            ftEntry* entry = extraEntry(ref.entryId);
            int slot = game::isRam(entry) ? entry->m_slotIndex : -1;
            bool isHumanPad = !display::cpuPlayer(ref) && !(slot >= 0 && cpu::controlled(slot))
                              && !(game::replaySession() && !game::replayActive());
            display::ViewerPad rawPad;
            memset(&rawPad, 0, sizeof(rawPad));
            bool hasRaw = isHumanPad && display::inputViewerPad(extraHumanPort(ref), rawPad) && rawPad.connected != 0;

            if (!rawMode)
            {
                bool simStopped = game::frozen() || game::heldByOthers() || game::categoriesPaused()
                                  || game::otherStopBits() != 0u;
                if (simStopped && hasRaw)
                {
                    out = rawPad;
                    return true;
                }
                const soModuleEnumeration* m = game::fighterModules(ref.fighter);
                if (m != NULL && game::isRam(m->m_controllerModule))
                {
                    soControllerModule* cm = m->m_controllerModule;
                    soController* sc = cm->getController();
                    float lr = game::isRam(sc) ? sc->getLr() : 0.0f;
                    // P+ ButtonPresses.asm stores remap-aware analog shield
                    // L/R (0..1; 0 when remapped away from Shield) in
                    // LA-Float[36..37] with 0.30f minimum light-shield press.
                    if (game::isRam(m->m_workManageModule))
                    {
                        const void* work = reinterpret_cast<const void*>(game::wordAt(m->m_workManageModule, 0x20));
                        if (game::isRam(work) && game::wordAt(work, 0x18) > 37u)
                        {
                            const float* floats = reinterpret_cast<const float*>(game::wordAt(work, 0x14));
                            if (game::isRam(floats))
                            {
                                float ppL = floats[36];
                                float ppR = floats[37];
                                if (ppL >= 0.30f && ppL > lr)
                                {
                                    lr = ppL;
                                }
                                if (ppR >= 0.30f && ppR > lr)
                                {
                                    lr = ppR;
                                }
                            }
                        }
                    }
                    viewerActionInputToPad(cm->getButton().m_mask, lr, cm->getStickX(), cm->getStickY(),
                                           cm->getSubStickX(), cm->getSubStickY(), hasRaw ? &rawPad : NULL, out);
                    return true;
                }
            }

            if (hasRaw)
            {
                out = rawPad;
                return true;
            }
            if (game::isRam(entry) && game::isRam(entry->m_input))
            {
                const void* aiIn = reinterpret_cast<const void*>(game::wordAt(entry->m_input, kAiInputMain));
                if (game::isRam(aiIn))
                {
                    viewerAiInputToPad(game::wordAt(aiIn, kAiButtons), floatAt(aiIn, kAiStickX),
                                       floatAt(aiIn, kAiStickY), floatAt(aiIn, kAiTrigL),
                                       floatAt(aiIn, kAiTrigR), out);
                    return true;
                }
            }
            out.controllerType = kViewerGcc;
            return true;
        }

        void unitPoint72(int idx, float& ox, float& oy);

        // 24-segment unit circle starting at North (0, +1) clockwise (15 deg/step).
        // Delegates to unitPoint72 (0 = East CCW, 5 deg/step) to avoid a second table.
        void unitPoint24(int idx, float& ox, float& oy)
        {
            unitPoint72(18 - idx * 3, ox, oy);
        }

        // Sub-pixel Gouraud alpha-feathered AA skirt widths (in 480p scanlines) for
        // curved & diagonal untextured GX polygons: silky at 1080p+, crisp at 480i.
        static const float kAaOuter = 0.72f;
        static const float kAaInner = 0.56f;

        // Single-pass convex regular polygon (segs = 8 or 24): zero overlapping alpha.
        void fillPoly(float cx, float cy, float rx, float ry, int segs, gfx::Rgba col)
        {
            col = cardCol(col);
            int stride = 24 / segs;
            gfx::prepare();
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, static_cast<u16>(segs + 2));
            gfx::vertex(cx, cy, col);
            for (int i = 0; i <= segs; i++)
            {
                float ux, uy;
                unitPoint24((i % segs) * stride, ux, uy);
                gfx::vertex(cx + ux * rx, cy - uy * ry, col);
            }
        }

        // Single-pass watertight mitered ring with independent outer/inner vertex colors.
        void drawPolyRingGrad(float cx, float cy, float outRx, float outRy, float inRx, float inRy, int segs,
                              gfx::Rgba outCol, gfx::Rgba inCol)
        {
            outCol = cardCol(outCol);
            inCol = cardCol(inCol);
            int stride = 24 / segs;
            gfx::prepare();
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, static_cast<u16>((segs + 1) * 2));
            for (int i = 0; i <= segs; i++)
            {
                float ux, uy;
                unitPoint24((i % segs) * stride, ux, uy);
                gfx::vertex(cx + ux * outRx, cy - uy * outRy, outCol);
                gfx::vertex(cx + ux * inRx, cy - uy * inRy, inCol);
            }
        }

        void fillPolyAA(float cx, float cy, float rx, float ry, int segs, float xs, gfx::Rgba col)
        {
            fillPoly(cx, cy, rx, ry, segs, col);
            drawPolyRingGrad(cx, cy, rx + kAaOuter * xs, ry + kAaOuter, rx, ry, segs, col & 0xFFFFFF00u, col);
        }

        void drawPolyRingAA(float cx, float cy, float outRx, float outRy, float inRx, float inRy, int segs, float xs,
                            gfx::Rgba col, bool innerFeather)
        {
            gfx::Rgba zero = col & 0xFFFFFF00u;
            drawPolyRingGrad(cx, cy, outRx, outRy, inRx, inRy, segs, col, col);
            drawPolyRingGrad(cx, cy, outRx + kAaOuter * xs, outRy + kAaOuter, outRx, outRy, segs, zero, col);
            if (innerFeather && inRx > kAaInner * xs && inRy > kAaInner)
            {
                drawPolyRingGrad(cx, cy, inRx, inRy, inRx - kAaInner * xs, inRy - kAaInner, segs, col, zero);
            }
        }

        // 14-point convex stadium perimeter (horizontal or vertical), clockwise.
        void stadiumPerimeter(float x, float y, float w, float h, float xs, float* outX, float* outY)
        {
            float safeXs = xs > 0.01f ? xs : 1.0f;
            if (w >= h * safeXs)
            {
                float ry = h * 0.5f;
                float rx = ry * safeXs;
                if (rx > w * 0.5f)
                {
                    rx = w * 0.5f;
                }
                float cy = y + ry;
                float rcx = x + w - rx;
                float lcx = x + rx;
                for (int k = 0; k < 7; k++)
                {
                    float ux, uy;
                    unitPoint24(k * 2, ux, uy);
                    outX[k] = rcx + ux * rx;
                    outY[k] = cy - uy * ry;
                }
                for (int k = 0; k < 7; k++)
                {
                    float ux, uy;
                    unitPoint24((12 + k * 2) % 24, ux, uy);
                    outX[7 + k] = lcx + ux * rx;
                    outY[7 + k] = cy - uy * ry;
                }
            }
            else
            {
                float rx = w * 0.5f;
                float ry = rx / safeXs;
                if (ry > h * 0.5f)
                {
                    ry = h * 0.5f;
                }
                float cx = x + rx;
                float tcy = y + ry;
                float bcy = y + h - ry;
                for (int k = 0; k < 7; k++)
                {
                    float ux, uy;
                    unitPoint24((18 + k * 2) % 24, ux, uy);
                    outX[k] = cx + ux * rx;
                    outY[k] = tcy - uy * ry;
                }
                for (int k = 0; k < 7; k++)
                {
                    float ux, uy;
                    unitPoint24(6 + k * 2, ux, uy);
                    outX[7 + k] = cx + ux * rx;
                    outY[7 + k] = bcy - uy * ry;
                }
            }
        }

        // Single-pass convex stadium fill (zero overlapping circles/rects).
        void fillStadium(float x, float y, float w, float h, float xs, gfx::Rgba col)
        {
            if (w <= 0.5f || h <= 0.5f)
            {
                return;
            }
            col = cardCol(col);
            float px[kStadiumPts], py[kStadiumPts];
            stadiumPerimeter(x, y, w, h, xs, px, py);
            gfx::prepare();
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, static_cast<u16>(kStadiumPts + 2));
            gfx::vertex(x + w * 0.5f, y + h * 0.5f, col);
            for (int i = 0; i <= kStadiumPts; i++)
            {
                int idx = i % kStadiumPts;
                gfx::vertex(px[idx], py[idx], col);
            }
        }

        // Single-pass watertight stadium ring with independent outer/inner vertex colors.
        void drawStadiumRingGrad(float x, float y, float w, float h, float xs, float thick, gfx::Rgba outCol,
                                 gfx::Rgba inCol)
        {
            float tx = thick * xs;
            float iw = w - 2.0f * tx;
            float ih = h - 2.0f * thick;
            if (iw <= 0.4f || ih <= 0.4f)
            {
                fillStadium(x, y, w, h, xs, inCol);
                return;
            }
            outCol = cardCol(outCol);
            inCol = cardCol(inCol);
            float ox[kStadiumPts], oy[kStadiumPts];
            float ix[kStadiumPts], iy[kStadiumPts];
            stadiumPerimeter(x, y, w, h, xs, ox, oy);
            stadiumPerimeter(x + tx, y + thick, iw, ih, xs, ix, iy);
            gfx::prepare();
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, static_cast<u16>((kStadiumPts + 1) * 2));
            for (int i = 0; i <= kStadiumPts; i++)
            {
                int idx = i % kStadiumPts;
                gfx::vertex(ox[idx], oy[idx], outCol);
                gfx::vertex(ix[idx], iy[idx], inCol);
            }
        }

        void fillStadiumAA(float x, float y, float w, float h, float xs, gfx::Rgba col)
        {
            fillStadium(x, y, w, h, xs, col);
            float fx = kAaOuter * xs;
            drawStadiumRingGrad(x - fx, y - kAaOuter, w + 2.0f * fx, h + 2.0f * kAaOuter, xs, kAaOuter,
                                col & 0xFFFFFF00u, col);
        }

        void drawStadiumRingAA(float x, float y, float w, float h, float xs, float thick, gfx::Rgba col,
                               bool innerFeather)
        {
            gfx::Rgba zero = col & 0xFFFFFF00u;
            drawStadiumRingGrad(x, y, w, h, xs, thick, col, col);
            float fx = kAaOuter * xs;
            drawStadiumRingGrad(x - fx, y - kAaOuter, w + 2.0f * fx, h + 2.0f * kAaOuter, xs, kAaOuter, zero, col);
            if (innerFeather)
            {
                float tx = thick * xs;
                float iw = w - 2.0f * tx;
                float ih = h - 2.0f * thick;
                if (iw > 2.0f * kAaInner * xs + 0.5f && ih > 2.0f * kAaInner + 0.5f)
                {
                    drawStadiumRingGrad(x + tx, y + thick, iw, ih, xs, kAaInner, col, zero);
                }
            }
        }

        // Hollow-to-solid circular button: colored ring + optional label idle,
        // solid colored disc + optional crisp dark cutout label when pressed.
        void drawCircleBtn(float cx, float cy, float r, float xs, gfx::Rgba col, bool pressed, const char* label,
                           float capSize, LabelBatch& labels)
        {
            float rx = r * xs;
            const float rim = (r >= 7.5f) ? 1.35f : 1.2f;
            const float halo = 0.85f;
            drawPolyRingAA(cx, cy, rx + halo * xs, r + halo, rx - 0.3f * xs, r - 0.3f, 24, xs, kColHalo, false);
            if (pressed)
            {
                fillPolyAA(cx, cy, rx, r, 24, xs, col);
                labels.push(cx, cy, label, capSize, kColCutout, 0u);
            }
            else
            {
                fillPoly(cx, cy, rx - (rim - 0.2f) * xs, r - (rim - 0.2f), 24, kColInterior);
                drawPolyRingAA(cx, cy, rx, r, rx - rim * xs, r - rim, 24, xs, col, true);
                labels.push(cx, cy, label, capSize, col, 1u);
            }
        }

        // 72-segment unit circle (5 deg/step, 0 = East, 18 = North, CCW) for smooth
        // concentric GameCube kidney-bean X/Y arcs and semicircular end-caps.
        void unitPoint72(int idx, float& ox, float& oy)
        {
            static const float kSin19[19] = {
                0.000000f, 0.087156f, 0.173648f, 0.258819f, 0.342020f, 0.422618f, 0.500000f,
                0.573576f, 0.642788f, 0.707107f, 0.766044f, 0.819152f, 0.866025f, 0.906308f,
                0.939693f, 0.965926f, 0.984808f, 0.996195f, 1.000000f
            };
            int i = idx % 72;
            if (i < 0)
            {
                i += 72;
            }
            int q = i / 18;
            int k = i % 18;
            if (q == 0)
            {
                ox = kSin19[18 - k];
                oy = kSin19[k];
            }
            else if (q == 1)
            {
                ox = -kSin19[k];
                oy = kSin19[18 - k];
            }
            else if (q == 2)
            {
                ox = -kSin19[18 - k];
                oy = -kSin19[k];
            }
            else
            {
                ox = kSin19[k];
                oy = -kSin19[18 - k];
            }
        }

        // Closed counter-clockwise perimeter of a rounded annular kidney-bean arc
        // concentric with (acx, acy) from idx0..idx1 (5 deg/step, idx1 > idx0).
        int beanPerimeter(float acx, float acy, float arcR, float halfT, float xs, int idx0, int idx1, float* outX,
                          float* outY)
        {
            int n = 0;
            float rOut = arcR + halfT;
            float rIn = arcR - halfT;
            for (int i = idx0; i <= idx1; i++)
            {
                float c, s;
                unitPoint72(i, c, s);
                outX[n] = acx + rOut * c * xs;
                outY[n] = acy - rOut * s;
                n++;
            }
            float c1, s1;
            unitPoint72(idx1, c1, s1);
            for (int k = 1; k <= 5; k++)
            {
                float c, s;
                unitPoint72(idx1 + k * 6, c, s);
                outX[n] = acx + (arcR * c1 + halfT * c) * xs;
                outY[n] = acy - (arcR * s1 + halfT * s);
                n++;
            }
            for (int i = idx1; i >= idx0; i--)
            {
                float c, s;
                unitPoint72(i, c, s);
                outX[n] = acx + rIn * c * xs;
                outY[n] = acy - rIn * s;
                n++;
            }
            float c0, s0;
            unitPoint72(idx0, c0, s0);
            for (int k = 1; k <= 5; k++)
            {
                float c, s;
                unitPoint72(idx0 + 36 + k * 6, c, s);
                outX[n] = acx + (arcR * c0 + halfT * c) * xs;
                outY[n] = acy - (arcR * s0 + halfT * s);
                n++;
            }
            return n;
        }

        // Zero-overlap fill of a rounded annular kidney-bean (curved strip + 2 disjoint end-cap fans).
        void fillBean(float acx, float acy, float arcR, float halfT, float xs, int idx0, int idx1, gfx::Rgba col)
        {
            col = cardCol(col);
            int steps = idx1 - idx0 + 1;
            float rOut = arcR + halfT;
            float rIn = arcR - halfT;
            gfx::prepare();
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, static_cast<u16>(steps * 2));
            for (int i = idx0; i <= idx1; i++)
            {
                float c, s;
                unitPoint72(i, c, s);
                gfx::vertex(acx + rOut * c * xs, acy - rOut * s, col);
                gfx::vertex(acx + rIn * c * xs, acy - rIn * s, col);
            }
            float c1, s1;
            unitPoint72(idx1, c1, s1);
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 8);
            gfx::vertex(acx + arcR * c1 * xs, acy - arcR * s1, col);
            for (int k = 0; k <= 6; k++)
            {
                float c, s;
                unitPoint72(idx1 + k * 6, c, s);
                gfx::vertex(acx + (arcR * c1 + halfT * c) * xs, acy - (arcR * s1 + halfT * s), col);
            }
            float c0, s0;
            unitPoint72(idx0, c0, s0);
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 8);
            gfx::vertex(acx + arcR * c0 * xs, acy - arcR * s0, col);
            for (int k = 0; k <= 6; k++)
            {
                float c, s;
                unitPoint72(idx0 + 36 + k * 6, c, s);
                gfx::vertex(acx + (arcR * c0 + halfT * c) * xs, acy - (arcR * s0 + halfT * s), col);
            }
        }

        // Single-pass watertight constant-width outline ring around a curved kidney-bean arc.
        void drawBeanRingGrad(float acx, float acy, float arcR, float outT, float inT, float xs, int idx0, int idx1,
                              gfx::Rgba outCol, gfx::Rgba inCol)
        {
            outCol = cardCol(outCol);
            inCol = cardCol(inCol);
            float ox[36], oy[36], ix[36], iy[36];
            int n = beanPerimeter(acx, acy, arcR, outT, xs, idx0, idx1, ox, oy);
            beanPerimeter(acx, acy, arcR, inT, xs, idx0, idx1, ix, iy);
            gfx::prepare();
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, static_cast<u16>((n + 1) * 2));
            for (int i = 0; i <= n; i++)
            {
                int k = i % n;
                gfx::vertex(ox[k], oy[k], outCol);
                gfx::vertex(ix[k], iy[k], inCol);
            }
        }

        void drawBeanRingAA(float acx, float acy, float arcR, float outT, float inT, float xs, int idx0, int idx1,
                            gfx::Rgba col, bool innerFeather)
        {
            gfx::Rgba zero = col & 0xFFFFFF00u;
            drawBeanRingGrad(acx, acy, arcR, outT, inT, xs, idx0, idx1, col, col);
            drawBeanRingGrad(acx, acy, arcR, outT + kAaOuter, outT, xs, idx0, idx1, zero, col);
            if (innerFeather && inT > kAaInner + 0.2f)
            {
                drawBeanRingGrad(acx, acy, arcR, inT, inT - kAaInner, xs, idx0, idx1, col, zero);
            }
        }

        // Hollow-to-solid concentric GameCube kidney-bean button (X / Y).
        void drawBeanBtn(float acx, float acy, float arcR, float halfT, float xs, int idx0, int idx1, gfx::Rgba col,
                         bool pressed, const char* label, float capSize, LabelBatch& labels)
        {
            const float rim = 1.05f;
            const float halo = 0.85f;
            drawBeanRingAA(acx, acy, arcR, halfT + halo, halfT - 0.3f, xs, idx0, idx1, kColHalo, false);
            if (pressed)
            {
                fillBean(acx, acy, arcR, halfT, xs, idx0, idx1, col);
                drawBeanRingGrad(acx, acy, arcR, halfT + kAaOuter, halfT, xs, idx0, idx1, col & 0xFFFFFF00u, col);
            }
            else
            {
                fillBean(acx, acy, arcR, halfT - (rim - 0.2f), xs, idx0, idx1, kColInterior);
                drawBeanRingAA(acx, acy, arcR, halfT, halfT - rim, xs, idx0, idx1, col, true);
            }
            if (label != NULL && label[0] != '\0')
            {
                int m0 = (idx0 + idx1) >> 1;
                int m1 = (idx0 + idx1 + 1) >> 1;
                float c0, s0, c1, s1;
                unitPoint72(m0, c0, s0);
                unitPoint72(m1, c1, s1);
                float mc = 0.5f * (c0 + c1);
                float ms = 0.5f * (s0 + s1);
                labels.push(acx + arcR * mc * xs, acy - arcR * ms - 0.35f, label, capSize,
                            pressed ? kColCutout : col, pressed ? 0u : 1u);
            }
        }

        // Hollow-to-solid rounded stadium button (GC Z, Classic ZL/ZR, Nunchuk Z, Wii B).
        void drawStadiumBtn(float cx, float cy, float w, float h, float xs, gfx::Rgba col, bool pressed,
                            const char* label, float capSize, LabelBatch& labels)
        {
            float x = cx - w * 0.5f;
            float y = cy - h * 0.5f;
            const float rim = (h <= 9.5f) ? 1.15f : 1.3f;
            const float halo = 0.85f;
            drawStadiumRingAA(x - halo * xs, y - halo, w + 2.0f * halo * xs, h + 2.0f * halo, xs, halo + 0.3f,
                              kColHalo, false);
            if (pressed)
            {
                fillStadiumAA(x, y, w, h, xs, col);
                labels.push(cx, cy - 0.4f, label, capSize, kColCutout, 0u);
            }
            else
            {
                float ix = (rim - 0.2f) * xs;
                float iy = rim - 0.2f;
                fillStadium(x + ix, y + iy, w - 2.0f * ix, h - 2.0f * iy, xs, kColInterior);
                drawStadiumRingAA(x, y, w, h, xs, rim, col, true);
                labels.push(cx, cy - 0.4f, label, capSize, col, 1u);
            }
        }

        // Convex rounded-outer / flat-inner bar fill for smooth analog trigger progress.
        void fillHalfRoundedBar(float ix, float iy, float iw, float ih, float fw, float xs, bool fillRightToLeft,
                                gfx::Rgba col)
        {
            if (fw <= 0.35f || ih <= 0.5f)
            {
                return;
            }
            float ry = ih * 0.5f;
            float rx = ry * xs;
            float cy = iy + ry;
            col = cardCol(col);
            if (fw <= rx)
            {
                // Very light analog pull: stay strictly inside the semicircular outer tip.
                float inset = rx * 0.22f;
                float sw = fw - inset * 0.5f;
                if (sw < 0.8f * xs)
                {
                    sw = 0.8f * xs;
                }
                float sx = fillRightToLeft ? (ix + iw - inset - sw) : (ix + inset);
                gfx::fillRect(sx, iy + ih * 0.18f, sw, ih * 0.64f, col);
                return;
            }
            gfx::prepare();
            GXBegin(GX_TRIANGLEFAN, GX_VTXFMT1, 11);
            if (!fillRightToLeft)
            {
                float lcx = ix + rx;
                float edgeX = ix + fw;
                gfx::vertex(ix + fw * 0.5f, cy, col);
                for (int k = 0; k < 7; k++)
                {
                    float ux, uy;
                    unitPoint24((12 + k * 2) % 24, ux, uy);
                    gfx::vertex(lcx + ux * rx, cy - uy * ry, col);
                }
                gfx::vertex(edgeX, iy, col);
                gfx::vertex(edgeX, iy + ih, col);
                gfx::vertex(lcx, iy + ih, col);
            }
            else
            {
                float rcx = ix + iw - rx;
                float edgeX = ix + iw - fw;
                gfx::vertex(ix + iw - fw * 0.5f, cy, col);
                for (int k = 0; k < 7; k++)
                {
                    float ux, uy;
                    unitPoint24(k * 2, ux, uy);
                    gfx::vertex(rcx + ux * rx, cy - uy * ry, col);
                }
                gfx::vertex(edgeX, iy + ih, col);
                gfx::vertex(edgeX, iy, col);
                gfx::vertex(rcx, iy, col);
            }
        }

        // Two-stage mirrored analog + digital trigger bar (L fills L->R with click cap
        // on right; R mirrors R->L with click cap on left).
        void drawTriggerBar(float x, float y, float w, float h, float xs, u8 analog, bool digital,
                            bool fillRightToLeft, u8 controllerType = kViewerGcc,
                            gfx::Rgba analogCol = kColTrigAnalog)
        {
            const float rim = 1.25f;
            const float halo = 0.85f;
            drawStadiumRingAA(x - halo * xs, y - halo, w + 2.0f * halo * xs, h + 2.0f * halo, xs, halo + 0.3f,
                              kColHalo, false);

            float ix = x + (rim - 0.25f) * xs;
            float iy = y + (rim - 0.25f);
            float iw = w - 2.0f * (rim - 0.25f) * xs;
            float ih = h - 2.0f * (rim - 0.25f);

            if (digital)
            {
                fillStadiumAA(x, y, w, h, xs, kColWhite);
                return;
            }

            fillStadium(ix, iy, iw, ih, xs, kColInterior);

            // Analog zone (84%) + inner digital-click zone (16%).
            const float kAnalogFrac = 0.84f;
            float analogW = iw * kAnalogFrac;

            float aFrac = viewerTriggerFill(analog, false, controllerType);
            if (aFrac > 0.01f)
            {
                fillHalfRoundedBar(ix, iy, iw, ih, analogW * aFrac, xs, fillRightToLeft, analogCol);
            }

            // Outer white stadium ring drawn on top so ends stay mathematically crisp.
            drawStadiumRingAA(x, y, w, h, xs, rim, kColWhiteDim, true);
        }

        // Bare hollow stick gate (segs = 8 for GC/Nunchuk octagon, 24 for Classic circle).
        void drawStickGate(float cx, float cy, float r, float xs, int segs, s8 rawX, s8 rawY, gfx::Rgba rimCol,
                           gfx::Rgba dotCol, gfx::Rgba stemCol, float dotR)
        {
            float rx = r * xs;
            const float rim = 1.6f;
            const float halo = 0.9f;
            drawPolyRingAA(cx, cy, rx + halo * xs, r + halo, rx - 0.3f * xs, r - 0.3f, segs, xs, kColHalo, false);
            fillPoly(cx, cy, rx - (rim - 0.25f) * xs, r - (rim - 0.25f), segs, kColInterior);
            drawPolyRingAA(cx, cy, rx, r, rx - rim * xs, r - rim, segs, xs, rimCol, true);

            float nx, ny;
            viewerStickNorm(rawX, rawY, nx, ny);
            float travel = (r - rim) - dotR;
            float tx = cx + nx * travel * xs;
            float ty = cy - ny * travel;
            if (nx != 0.0f || ny != 0.0f)
            {
                gfx::Rgba stCol = cardCol(stemCol);
                gfx::lineBegin(GX_LINES, 2, 10);
                gfx::vertex(cx, cy, stCol);
                gfx::vertex(tx, ty, stCol);
            }
            // Dark-rimmed stick cap stays readable even when resting over the white/yellow gate rim.
            fillPolyAA(tx, ty, (dotR + 0.9f) * xs, dotR + 0.9f, 24, xs, 0x080808E8u);
            fillPolyAA(tx, ty, dotR * xs, dotR, 24, xs, dotCol);
        }

        // Zero-overlap 5-part D-Pad cross: subtle hollow frame when idle, individual
        // directional arms light solid crisp white on press.
        void drawDpadCross(float cx, float cy, float arm, float thick, float xs, u32 buttons)
        {
            int dx, dy;
            viewerDpadDir(buttons, dx, dy);
            const float hA = arm, hAx = arm * xs, hT = thick * 0.5f, hTx = hT * xs;
            const float stub = hA - hT, stubX = stub * xs, b = 1.15f, bx = b * xs;
            const float oh = 1.0f, ohx = oh * xs;
            const float hw = 2.0f * hTx, hh = 2.0f * hT;
            const float parts[5][4] = {
                {cx - hTx, cy - hT, hw, hh},
                {cx - hTx, cy - hA, hw, stub},
                {cx - hTx, cy + hT, hw, stub},
                {cx - hAx, cy - hT, stubX, hh},
                {cx + hTx, cy - hT, stubX, hh}
            };
            const gfx::Rgba haloCol = cardCol(kColHalo);
            for (int i = 0; i < 5; i++)
            {
                float px = parts[i][0] - (i < 4 ? ohx : 0.0f);
                float py = parts[i][1] - ((i == 0 || i == 1 || i >= 3) ? oh : 0.0f);
                float pw = parts[i][2] + (i < 3 ? 2.0f * ohx : ohx);
                float ph = parts[i][3] + ((i == 0 || i >= 3) ? 2.0f * oh : oh);
                if (i == 2) py = cy + hT + oh;
                if (i == 4) px = cx + hTx + ohx;
                gfx::fillRect(px, py, pw, ph, haloCol);
            }

            const gfx::Rgba intCol = cardCol(kColInterior);
            const gfx::Rgba actCol = cardCol(kColWhite);
            const gfx::Rgba cols[5] = {
                intCol,
                dy > 0 ? actCol : intCol,
                dy < 0 ? actCol : intCol,
                dx < 0 ? actCol : intCol,
                dx > 0 ? actCol : intCol
            };
            for (int i = 0; i < 5; i++)
            {
                gfx::fillRect(parts[i][0], parts[i][1], parts[i][2], parts[i][3], cols[i]);
            }

            const gfx::Rgba rim = cardCol((dx != 0 || dy != 0) ? kColWhite : kColDpadIdle);
            const float rims[12][4] = {
                {cx - hTx, cy - hA, hw, b},
                {cx - hTx, cy - hA + b, bx, stub - b},
                {cx + hTx - bx, cy - hA + b, bx, stub - b},
                {cx - hTx, cy + hA - b, hw, b},
                {cx - hTx, cy + hT, bx, stub - b},
                {cx + hTx - bx, cy + hT, bx, stub - b},
                {cx - hAx, cy - hT, bx, hh},
                {cx - hAx + bx, cy - hT, stubX, b},
                {cx - hAx + bx, cy + hT - b, stubX, b},
                {cx + hAx - bx, cy - hT, bx, hh},
                {cx + hTx - bx, cy - hT, stubX, b},
                {cx + hTx - bx, cy + hT - b, stubX, b}
            };
            for (int i = 0; i < 12; i++)
            {
                gfx::fillRect(rims[i][0], rims[i][1], rims[i][2], rims[i][3], rim);
            }
        }

        void drawDualTag(float cx, float y, int playerNo, bool cpu)
        {
            char tag[8];
            viewerTagText(playerNo, cpu, tag);
            drawShadowCapCenter(cx, y, tag, cardCol(cpu ? kColTagCpu : kColTagP1), 7.2f);
        }

        struct ViewerBtnDef {
            u32 mask;
            gfx::Rgba col;
            const char* lbl;
            u8 kind;  // 0 = circle (p1 = r*10), 1 = stadium (p1 = w*10, p2 = h*10)
            u8 p1;
            u8 p2;
            u8 cap10;
            s16 cx10;
            s16 cy10;
        };

#ifdef __MWERKS__
#pragma dont_inline on
#endif
        void drawViewerBtnList(float x, float y, float xs, u32 buttons, bool showLabels,
                               const ViewerBtnDef* defs, int count, LabelBatch& labels)
        {
            for (int i = 0; i < count; i++)
            {
                const ViewerBtnDef& d = defs[i];
                const float cx = x + static_cast<float>(d.cx10) * 0.1f * xs;
                const float cy = y + static_cast<float>(d.cy10) * 0.1f;
                const bool on = (buttons & d.mask) != 0u;
                const char* lb = showLabels ? d.lbl : NULL;
                const float cap = static_cast<float>(d.cap10) * 0.1f;
                if (d.kind == 0u)
                {
                    drawCircleBtn(cx, cy, static_cast<float>(d.p1) * 0.1f, xs, d.col, on, lb, cap, labels);
                }
                else
                {
                    drawStadiumBtn(cx, cy, static_cast<float>(d.p1) * 0.1f * xs, static_cast<float>(d.p2) * 0.1f,
                                   xs, d.col, on, lb, cap, labels);
                }
            }
        }

        // ---- 1. GameCube Controller (118u x 55v bare wireframe) ------------------
        void drawGccViewer(const ui::layout::Box& b, int playerNo, bool cpu, bool showTag, bool showLabels,
                           const display::ViewerPad& pad)
        {
            float xs = gfx::xScale();
            float x = b.x0, y = b.y0;
            LabelBatch labels;
            labels.clear();

            drawTriggerBar(x + 2.5f * xs, y + 1.8f, 29.5f * xs, 7.6f, xs, pad.lTrig,
                           (pad.buttons & game::kPadL) != 0, false);
            drawTriggerBar(x + 58.0f * xs, y + 1.8f, 29.5f * xs, 7.6f, xs, pad.rTrig,
                           (pad.buttons & game::kPadR) != 0, true);
            drawStickGate(x + 17.2f * xs, y + 31.5f, 14.2f, xs, 8, pad.sx, pad.sy, kColWhite, kColWhite,
                          kColStemWhite, 3.55f);
            drawStickGate(x + 56.5f * xs, y + 42.5f, 10.2f, xs, 8, pad.cx, pad.cy, kColYellowC, kColYellowC,
                          kColStemYellow, 2.85f);
            drawDpadCross(x + 35.5f * xs, y + 44.5f, 5.2f, 3.1f, xs, pad.buttons);

            float ax = x + 95.0f * xs, ay = y + 35.0f;
            drawBeanBtn(ax, ay, 16.8f, 4.85f, xs, 18, 24, kColWhite, (pad.buttons & game::kPadY) != 0,
                        showLabels ? "Y" : NULL, 4.9f, labels);
            drawBeanBtn(ax, ay, 16.8f, 4.85f, xs, -1, 5, kColWhite, (pad.buttons & game::kPadX) != 0,
                        showLabels ? "X" : NULL, 4.9f, labels);

            static const ViewerBtnDef kGccBtns[3] = {
                {game::kPadZ, kColPurpleZ, "Z", 1, 210, 78, 38, 1035, 56},
                {game::kPadA, kColGreenA,  "A", 0, 84,  0,  68, 950,  350},
                {game::kPadB, kColRedB,    "B", 0, 53,  0,  45, 786,  433}
            };
            drawViewerBtnList(x, y, xs, pad.buttons, showLabels, kGccBtns, 3, labels);
            labels.flush(xs);
            if (showTag) drawDualTag(x + 45.0f * xs, y + 1.6f, playerNo, cpu);
        }

        // ---- 2. Classic Controller (118u x 55v bare wireframe) -------------------
        void drawClassicViewer(const ui::layout::Box& b, int playerNo, bool cpu, bool showTag, bool showLabels,
                               const display::ViewerPad& pad)
        {
            float xs = gfx::xScale();
            float x = b.x0, y = b.y0;
            LabelBatch labels;
            labels.clear();

            drawTriggerBar(x + 2.0f * xs, y + 1.8f, 26.0f * xs, 7.6f, xs, pad.lTrig,
                           (pad.buttons & game::kPadL) != 0, false, kViewerClassic);
            drawTriggerBar(x + 90.0f * xs, y + 1.8f, 26.0f * xs, 7.6f, xs, pad.rTrig,
                           (pad.buttons & game::kPadR) != 0, true, kViewerClassic);
            drawDpadCross(x + 14.0f * xs, y + 27.5f, 9.0f, 5.4f, xs, pad.buttons);
            drawStickGate(x + 39.0f * xs, y + 40.0f, 11.6f, xs, 24, pad.sx, pad.sy, kColWhite, kColWhite,
                          kColStemWhite, 3.2f);
            drawStickGate(x + 67.0f * xs, y + 40.0f, 11.6f, xs, 24, pad.cx, pad.cy, kColYellowC, kColYellowC,
                          kColStemYellow, 3.0f);

            static const ViewerBtnDef kClassicBtns[6] = {
                {game::kPadClassicZL, kColPurpleZ, "ZL", 1, 175, 78, 36, 395,  56},
                {game::kPadClassicZR, kColPurpleZ, "ZR", 1, 175, 78, 36, 785,  56},
                {game::kPadX,         kColWhite,   "X",  0, 54,  0,  46, 995,  176},
                {game::kPadY,         kColWhite,   "Y",  0, 54,  0,  46, 881,  290},
                {game::kPadA,         kColGreenA,  "A",  0, 54,  0,  46, 1109, 290},
                {game::kPadB,         kColRedB,    "B",  0, 54,  0,  46, 995,  404}
            };
            drawViewerBtnList(x, y, xs, pad.buttons, showLabels, kClassicBtns, 6, labels);
            labels.flush(xs);
            if (showTag) drawDualTag(x + 59.0f * xs, y + 1.6f, playerNo, cpu);
        }

        // ---- 3. Sideways Wii Remote (118u x 55v bare wireframe) ------------------
        void drawSidewaysViewer(const ui::layout::Box& b, int playerNo, bool cpu, bool showTag, bool showLabels,
                                const display::ViewerPad& pad)
        {
            float xs = gfx::xScale();
            float x = b.x0, y = b.y0;
            LabelBatch labels;
            labels.clear();

            drawDpadCross(x + 17.5f * xs, y + 31.5f, 11.0f, 6.4f, xs, pad.buttons);
            static const ViewerBtnDef kSideBtns[4] = {
                {game::kPadWiiA, kColGreenA, "A", 0, 70,  0,  58, 495,  220},
                {game::kPadWiiB, kColRedB,   "B", 1, 170, 94, 54, 495,  425},
                {game::kPadWii1, kColWhite,  "1", 0, 78,  0,  64, 815,  315},
                {game::kPadWii2, kColWhite,  "2", 0, 78,  0,  64, 1045, 315}
            };
            drawViewerBtnList(x, y, xs, pad.buttons, showLabels, kSideBtns, 4, labels);
            labels.flush(xs);
            if (showTag) drawDualTag(x + 59.0f * xs, y + 1.8f, playerNo, cpu);
        }

        // ---- 4. Wii Remote + Nunchuk (118u x 55v bare wireframe) -----------------
        void drawNunchukViewer(const ui::layout::Box& b, int playerNo, bool cpu, bool showTag, bool showLabels,
                               const display::ViewerPad& pad)
        {
            float xs = gfx::xScale();
            float x = b.x0, y = b.y0;
            LabelBatch labels;
            labels.clear();

            drawStickGate(x + 21.5f * xs, y + 35.5f, 14.2f, xs, 8, pad.sx, pad.sy, kColWhite, kColWhite,
                          kColStemWhite, 3.55f);
            drawDpadCross(x + 55.0f * xs, y + 32.5f, 8.5f, 5.0f, xs, pad.buttons);
            static const ViewerBtnDef kNunBtns[6] = {
                {game::kPadNunchukC,             kColWhite,   "C", 0, 50,  0,   42, 125,  82},
                {game::kPadZ,                    kColPurpleZ, "Z", 1, 175, 78,  38, 305,  82},
                {game::kPadWiiA | game::kPadA,   kColGreenA,  "A", 0, 68,  0,   56, 795,  220},
                {game::kPadWiiB | game::kPadB,   kColRedB,    "B", 1, 112, 144, 54, 795,  420},
                {game::kPadWii1,                 kColWhite,   "1", 0, 65,  0,   54, 1035, 220},
                {game::kPadWii2,                 kColWhite,   "2", 0, 65,  0,   54, 1035, 420}
            };
            drawViewerBtnList(x, y, xs, pad.buttons, showLabels, kNunBtns, 6, labels);
            labels.flush(xs);
            if (showTag) drawDualTag(x + 55.0f * xs, y + 1.8f, playerNo, cpu);
        }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

        void drawCard(const ui::layout::Box& b, int playerNo, bool cpu, bool showTag, bool showLabels,
                      const ViewerLayout& layout, const display::ViewerPad& pad)
        {
            s_cardDim = osd::fighterOcclusionAlpha(b.x0, b.y0, b.x1, b.y1) < 0.99f;
            if (layout.kind == kViewerClassic)
            {
                drawClassicViewer(b, playerNo, cpu, showTag, showLabels, pad);
            }
            else if (layout.kind == kViewerWiimote)
            {
                drawSidewaysViewer(b, playerNo, cpu, showTag, showLabels, pad);
            }
            else if (layout.kind == kViewerNunchuk)
            {
                drawNunchukViewer(b, playerNo, cpu, showTag, showLabels, pad);
            }
            else
            {
                drawGccViewer(b, playerNo, cpu, showTag, showLabels, pad);
            }
            s_cardDim = false;
        }
    }

    void inputViewerAttach()
    {
        freeNetPtr(s_hist);
        s_hist = allocNetArray<InputHistoryRing>(1);
        if (s_hist != NULL)
        {
            inputHistoryClear(*s_hist);
        }
#if TM_TEST_TELEMETRY
        freeNetPtr(s_debug);
        s_debug = allocNetArray<InputViewerDebugBlock>(1);
        if (s_debug == NULL)
        {
            return;
        }
        s_debug->magic = kDebugMagic;
        s_debug->overrideType = 0xFFu;
        TM_LOG("input_viewer: debug block at %08x\n", s_debug);
#endif
    }

    void inputViewerDetach()
    {
        freeNetPtr(s_hist);
#if TM_TEST_TELEMETRY
        freeNetPtr(s_debug);
#endif
    }

    void inputHistoryReset()
    {
        if (s_hist != NULL)
        {
            inputHistoryClear(*s_hist);
        }
    }

    void inputHistoryFrame()
    {
        if (s_hist == NULL)
        {
            return;
        }
        if (main::settings().inputHistory.mode == main::kInputHistOff)
        {
            if (s_hist->count != 0u || s_hist->hasLastFrame != 0u)
            {
                inputHistoryClear(*s_hist);
            }
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        if (n <= 0)
        {
            return;
        }
        int pick = 0;
        int bestP = 99;
        for (int i = 0; i < n; i++)
        {
            if (!display::cpuPlayer(refs[i]) && refs[i].playerNo < bestP)
            {
                bestP = refs[i].playerNo;
                pick = i;
            }
        }
        const s8 pno = static_cast<s8>(refs[pick].playerNo);
        if (s_hist->lastPlayer != pno)
        {
            inputHistoryClear(*s_hist);
            s_hist->lastPlayer = pno;
        }
        display::ViewerPad pad;
        readFighterViewerPad(refs[pick], main::settings().inputViewerOpts.mode == main::kViewerModeRawPad, pad);
        InputHistorySample sample;
        inputHistorySampleFromPad(pad, sample);
        inputHistoryPush(*s_hist, sample, game::trackerFrame());
    }

    namespace {
        // Bold 8-way fighting-game directional arrow (shaft + sharp head) with
        // dark halo casing so diagonals stay uniform and crisp at 1x IR 480i CRT.
        void drawHistoryArrowPoly(float cx, float cy, u8 dir, float xs, float scale, float expand, gfx::Rgba col)
        {
            if (dir < kHistDirE || dir > kHistDirSE)
            {
                return;
            }
            const float sc = ((dir & 1u) == 0u) ? (scale * 1.07f) : scale;
            float ux, uy;
            unitPoint72((dir - 1) * 9, ux, uy);
            const float px = -uy, py = ux;
            const float sx0 = (-5.8f - expand) * sc;
            const float sh = (2.2f + expand) * sc;
            const float hx1 = (6.6f + expand * 1.25f) * sc;
            const float hh = (5.4f + expand * 1.15f) * sc;
            // Shaft ends flush at x=0 and arrowhead starts flush at x=0 (zero halo overlap).
            const float pts[7][2] = {
                {sx0, sh}, {0.0f, sh}, {0.0f, -sh}, {sx0, -sh},
                {0.0f, hh}, {hx1, 0.0f}, {0.0f, -hh}
            };
            col = cardCol(col);
            gfx::prepare();
            for (int pass = 0; pass < 2; pass++)
            {
                int i0 = pass == 0 ? 0 : 4;
                int cnt = pass == 0 ? 4 : 3;
                GXBegin(pass == 0 ? GX_QUADS : GX_TRIANGLES, GX_VTXFMT1, static_cast<u16>(cnt));
                for (int k = 0; k < cnt; k++)
                {
                    float a = pts[i0 + k][0], b = pts[i0 + k][1];
                    gfx::vertex(cx + (ux * a + px * b) * xs, cy - (uy * a + py * b), col);
                }
            }
        }

        void drawHistoryDir(float cx, float cy, u8 dir, float xs, float scale, gfx::Rgba col)
        {
            if (dir == kHistDirNeutral)
            {
                fillPolyAA(cx, cy, 4.1f * xs, 4.1f, 12, xs, kColHalo);
                fillPolyAA(cx, cy, 2.4f * xs, 2.4f, 12, xs, kColWhiteDim);
                return;
            }
            drawHistoryArrowPoly(cx, cy, dir, xs, scale, 1.35f, kColHalo);
            drawHistoryArrowPoly(cx, cy, dir, xs, scale, 0.0f, col);
        }

        struct HistBtnDef {
            u32 mask;
            gfx::Rgba col;
            const char* lbl;
            u8 kind;    // 0 = circle, 1 = stadium, 2 = Y bean, 3 = X bean
            u8 offX10;  // center offset from bx (*0.1)
            u8 p1;      // radius*10 (circle) or w*10 (stadium)
            u8 p2;      // h*10 (stadium)
            u8 adv10;   // bx advance (*0.1)
            u8 cap10;   // label cap (*0.1)
            u8 classicOnly;
        };

        // Draws one history row's combat buttons using input_viewer.cpp's native OEM GX emblems.
        void drawHistoryButtons(float startX, float ry, float xs, const InputHistoryEntry& e, bool showLabels,
                                LabelBatch& labels)
        {
            float bx = startX;
            if (e.cDir != kHistDirNeutral)
            {
                if (showLabels)
                {
                    drawCircleBtn(bx + 7.2f * xs, ry, 6.2f, xs, kColYellowC, true, "C", 6.0f, labels);
                    drawHistoryDir(bx + 23.0f * xs, ry, e.cDir, xs, 0.96f, kColYellowC);
                    bx += 34.0f * xs;
                }
                else
                {
                    drawHistoryDir(bx + 8.0f * xs, ry, e.cDir, xs, 0.96f, kColYellowC);
                    bx += 19.0f * xs;
                }
            }

            static const HistBtnDef kWiiDefs[4] = {
                {game::kPadWii2, kColWhite, "2", 0, 74,  64,  0,   175, 60, 0},
                {game::kPadWii1, kColWhite, "1", 0, 74,  64,  0,   175, 60, 0},
                {game::kPadWiiA, kColWhite, "A", 0, 74,  64,  0,   175, 60, 0},
                {game::kPadWiiB, kColWhite, "B", 1, 100, 180, 102, 225, 60, 0}
            };
            static const HistBtnDef kNunDefs[6] = {
                {game::kPadA | game::kPadWiiA, kColGreenA,  "A", 0, 80,  70,  0,   185, 66, 0},
                {game::kPadB | game::kPadWiiB, kColRedB,    "B", 1, 100, 180, 102, 225, 60, 0},
                {game::kPadNunchukC,           kColWhite,   "C", 1, 100, 180, 102, 225, 60, 0},
                {game::kPadZ,                  kColPurpleZ, "Z", 1, 100, 180, 102, 225, 60, 0},
                {game::kPadWii1,               kColWhite,   "1", 0, 72,  62,  0,   170, 58, 0},
                {game::kPadWii2,               kColWhite,   "2", 0, 72,  62,  0,   170, 58, 0}
            };
            static const HistBtnDef kGccDefs[7] = {
                {game::kPadA,         kColGreenA,  "A",  0, 84,  74,  0,   195, 72, 0},
                {game::kPadB,         kColRedB,    "B",  0, 74,  64,  0,   175, 62, 0},
                {game::kPadY,         kColWhite,   "Y",  2, 122, 0,   0,   205, 56, 0},
                {game::kPadX,         kColWhite,   "X",  3, 0,   0,   0,   150, 56, 0},
                {game::kPadZ,         kColPurpleZ, "Z",  1, 104, 190, 102, 235, 60, 2},
                {game::kPadClassicZL, kColPurpleZ, "ZL", 1, 112, 206, 102, 250, 56, 1},
                {game::kPadClassicZR, kColPurpleZ, "ZR", 1, 112, 206, 102, 250, 56, 1}
            };

            const u8 ct = e.controllerType;
            const HistBtnDef* defs = (ct == kViewerWiimote) ? kWiiDefs
                                     : ((ct == kViewerNunchuk) ? kNunDefs : kGccDefs);
            const int cnt = (ct == kViewerWiimote) ? 4 : ((ct == kViewerNunchuk) ? 6 : 7);

            for (int i = 0; i < cnt; i++)
            {
                const HistBtnDef& d = defs[i];
                if ((d.classicOnly == 1u && ct != kViewerClassic)
                    || (d.classicOnly == 2u && ct == kViewerClassic)
                    || (e.buttons & d.mask) == 0u)
                {
                    continue;
                }
                const char* lb = showLabels ? d.lbl : NULL;
                const float cap = static_cast<float>(d.cap10) * 0.1f;
                const float cx = bx + static_cast<float>(d.offX10) * 0.1f * xs;
                if (d.kind == 0u)
                {
                    drawCircleBtn(cx, ry, static_cast<float>(d.p1) * 0.1f, xs, d.col, true, lb, cap, labels);
                }
                else if (d.kind == 1u)
                {
                    drawStadiumBtn(cx, ry, static_cast<float>(d.p1) * 0.1f * xs, static_cast<float>(d.p2) * 0.1f,
                                   xs, d.col, true, lb, cap, labels);
                }
                else if (d.kind == 2u)
                {
                    drawBeanBtn(cx, ry + 12.5f, 13.4f, 4.4f, xs, 18, 24, d.col, true, lb, cap, labels);
                }
                else
                {
                    drawBeanBtn(bx - 6.7f * xs, ry + 2.25f, 13.4f, 4.4f, xs, -1, 5, d.col, true, lb, cap, labels);
                }
                bx += static_cast<float>(d.adv10) * 0.1f * xs;
            }

            if (ct != kViewerWiimote && ct != kViewerNunchuk)
            {
                for (int t = 0; t < 2; t++)
                {
                    const u8 hardBit = t == 0 ? kHistTrigLHard : kHistTrigRHard;
                    const u8 lightBit = t == 0 ? kHistTrigLLight : kHistTrigRLight;
                    if ((e.trigState & (hardBit | lightBit)) == 0u)
                    {
                        continue;
                    }
                    const bool hard = (e.trigState & hardBit) != 0u;
                    const u8 analogFill = hard ? 150u : (ct == kViewerClassic ? 108u : 85u);
                    drawTriggerBar(bx + 0.9f * xs, ry - 5.2f, 20.4f * xs, 10.4f, xs, analogFill, hard,
                                   t != 0, ct, kColTrigLightHist);
                    if (showLabels)
                    {
                        labels.push(bx + 11.1f * xs, ry - 0.4f, t == 0 ? "L" : "R", 6.0f,
                                    hard ? kColCutout : kColWhite, hard ? 0u : 2u);
                    }
                    bx += 25.0f * xs;
                }
            }
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    void inputHistoryDraw(const game::MatchState& match)
    {
        if (s_hist == NULL || !match.running || match.paused || gfx::lineHeight(0.5f) <= 0.0f)
        {
            return;
        }
        const main::Settings& cfg = main::settings();
        if (cfg.inputHistory.mode == main::kInputHistOff || s_hist->count == 0u)
        {
            return;
        }
        const bool rightSide = (cfg.inputHistory.mode == main::kInputHistRight);
        const bool showBg = (cfg.inputHistory.bg != 0u);
        const bool showLabels = (cfg.inputViewerOpts.labels != 0u);
        const bool wide = gfx::widescreen();
        const float xs = gfx::xScale();
        const int vis = static_cast<int>(s_hist->count) < kInputHistVisible
                            ? static_cast<int>(s_hist->count)
                            : static_cast<int>(kInputHistVisible);

        float rowWidths[kInputHistVisible];
        float maxW43 = 49.0f;
        for (int i = 0; i < vis; i++)
        {
            const InputHistoryEntry* e = inputHistoryAt(*s_hist, i);
            float w43 = e != NULL ? inputHistoryRowContentW43(*e, showLabels) : 49.0f;
            rowWidths[i] = w43;
            if (w43 > maxW43)
            {
                maxW43 = w43;
            }
        }
        const bool sidebar = hudTrainingSidebarShown();
        const bool viewerRuns = game::trainingGameMode() || game::replaySession();
        float topClearY = 0.0f;
        if (rightSide)
        {
            if (!sidebar && viewerRuns)
            {
                float viewerBot = hudViewerColumnBottom(wide);
                if (viewerBot > 0.0f)
                {
                    topClearY = viewerBot + 6.0f;
                }
            }
        }
        else
        {
            float infoBot = hudInfoStackBottom(wide);
            if (infoBot > 0.0f)
            {
                topClearY = infoBot + 6.0f;
            }
        }
        const float sidebarLeft = sidebar ? ui::layout::trainingSidebarRoom(wide).x0 : 0.0f;
        const float maxBottomY = (cfg.display.hud == main::kMatchHudOn) ? 390.0f : 456.0f;
        const ui::layout::Box tb = ui::layout::topBand();
        const ui::layout::Box bounds =
            inputHistoryBounds(rightSide, wide, topClearY, sidebarLeft, maxW43, vis, maxBottomY, &tb);

        s_cardDim = osd::fighterOcclusionAlpha(bounds.x0, bounds.y0, bounds.x1, bounds.y1) < 0.99f;
        s_rowAlpha = 255u;

        // Pass 1: Borderless single-pass per-row monochrome smoked backing (exact 0x10101090u = 56%).
        const float rx1 = ui::style::snapPx(bounds.x1);
        if (showBg)
        {
            const gfx::Rgba bgCol = cardCol(0x10101090u);
            for (int i = 0; i < vis; i++)
            {
                const float rw = rowWidths[i] * xs;
                const float rx0 = ui::style::snapPx(rightSide ? (bounds.x1 - rw) : bounds.x0);
                const float ry0 = ui::style::snapPx(bounds.y0 + static_cast<float>(kInputHistPadY + i * kInputHistRowH));
                const float rDrawW = rightSide ? (rx1 - rx0) : ui::style::snapPx(rw);
                gfx::fillRect(rx0, ry0, rDrawW, static_cast<float>(kInputHistRowH), bgCol);
            }
        }

        // Pass 2 & 3: Per-row glyphs + tabular frame counts + native Button Labels.
        // Left-docked order:  [frames] [stick] [...buttons (L->R)]
        // Right-docked order: [...buttons (L->R)] [stick] [frames] (fixed right columns).
        const float numScale = ui::style::scaleForCap(9.2f);
        LabelBatch labels;
        for (int i = 0; i < vis; i++)
        {
            const InputHistoryEntry* e = inputHistoryAt(*s_hist, i);
            if (e == NULL)
            {
                continue;
            }
            // High-floor monotonic tail fade: Row 0 = 100%, Row 1..9 = 96% -> 80%.
            s_rowAlpha = (i == 0) ? 255u : static_cast<u8>(245 - (i - 1) * 5);
            const float rw = rowWidths[i] * xs;
            const float x0 = ui::style::snapPx(rightSide ? (bounds.x1 - rw) : bounds.x0);
            const float ry = bounds.y0 + static_cast<float>(kInputHistPadY + i * kInputHistRowH)
                             + static_cast<float>(kInputHistRowH) * 0.5f;

            // Right-aligned 2-digit tabular frame count (Solo-Gold on Row 0, pure white on older rows).
            char numBuf[4];
            unsigned f = e->frames;
            if (f > kInputHistMaxFrames) f = kInputHistMaxFrames;
            if (f >= 10u)
            {
                numBuf[0] = static_cast<char>('0' + (f / 10u));
                numBuf[1] = static_cast<char>('0' + (f % 10u));
                numBuf[2] = '\0';
            }
            else
            {
                numBuf[0] = static_cast<char>('0' + f);
                numBuf[1] = '\0';
            }
            const float numRight = rightSide ? (rx1 - 6.0f * xs) : (x0 + 24.0f * xs);
            const float numW = gfx::textTabularWidth(numBuf, numScale);
            const float numX = numRight - numW;
            const float numY = ui::style::textYForCap(ry - 4.6f, numScale);
            const gfx::Rgba numCol = (i == 0) ? 0xFFD400FFu : kColWhite;
            gfx::textTabular(numX + xs, numY + 1.0f, numBuf, cardCol(kColHalo), numScale, numScale);
            gfx::textTabular(numX, numY, numBuf, cardCol(numCol), numScale, numScale);

            // 8-way Main Stick arrow or bold neutral center pip.
            const float stickX = rightSide ? (rx1 - 36.5f * xs) : (x0 + 36.5f * xs);
            drawHistoryDir(stickX, ry, e->mainDir, xs, 1.0f, kColWhite);

            // Native input_viewer.cpp button & trigger emblems.
            const float btnsX = rightSide ? (x0 + 6.0f * xs) : (x0 + 49.0f * xs);
            labels.clear();
            drawHistoryButtons(btnsX, ry, xs, *e, showLabels, labels);
            labels.flush(xs);
        }

        s_rowAlpha = 255u;
        s_cardDim = false;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void inputViewerDraw(const game::MatchState& match, bool menuOpen)
    {
#if TM_TEST_TELEMETRY
        if (s_debug == NULL)
        {
            return;
        }
        InputViewerDebugBlock& dbg = *s_debug;
        dbg.cardsDrawn = 0;
#endif
        u8 who = main::settings().display.inputViewer;
        if (drillPracticeCpuInStandby())
        {
            who &= static_cast<u8>(~display::kWhoCpu);
        }
        if (!match.running || match.paused || menuOpen || who == display::kWhoNone)
        {
            return;
        }
        game::FighterRef refs[game::kMaxFighters];
        int n = game::listFighters(refs, game::kMaxFighters);
        int totalSlots = countInputViewerSlots(refs, n);
        bool showTag = totalSlots > 1;
        bool rawMode = (main::settings().inputViewerOpts.mode == main::kViewerModeRawPad);
        bool showLabels = (main::settings().inputViewerOpts.labels != 0);
        bool wide = gfx::widescreen();
        // When dual viewers sit side-by-side horizontally (slot 0 on right, slot 1 on left),
        // flip visual slot order so P1 reads on the left and CPU on the right (matching portraits).
        bool flipSideBySide = false;
        if (totalSlots == 2)
        {
            ui::layout::Box b0 = hudViewerCardBox(0, wide);
            ui::layout::Box b1 = hudViewerCardBox(1, wide);
            flipSideBySide = (b0.x0 > b1.x0);
        }

        int slot = 0;
        // Draw human fighters first, then CPU fighters, ordered by playerNo so P1 is always slot 0.
        for (int pass = 0; pass < 2 && slot < kMaxCards; pass++)
        {
            bool wantCpu = (pass == 1);
            if ((who & (wantCpu ? display::kWhoCpu : display::kWhoHuman)) == 0)
            {
                continue;
            }
            for (int p = 0; p < game::kMaxFighters && slot < kMaxCards; p++)
            {
                for (int i = 0; i < n; i++)
                {
                    if (refs[i].playerNo != p || display::cpuPlayer(refs[i]) != wantCpu)
                    {
                        continue;
                    }
                    display::ViewerPad pad;
                    readFighterViewerPad(refs[i], rawMode, pad);
#if TM_TEST_TELEMETRY
                    u8 type = (dbg.overrideType <= kViewerNunchuk) ? dbg.overrideType : pad.controllerType;
#else
                    u8 type = pad.controllerType;
#endif
                    int boxSlot = flipSideBySide ? (1 - slot) : slot;
                    drawCard(hudViewerCardBox(boxSlot, wide), refs[i].playerNo, wantCpu, showTag, showLabels,
                             viewerLayoutForType(type), pad);
#if TM_TEST_TELEMETRY
                    dbg.lastButtons[slot] = pad.buttons;
                    dbg.lastStickX[slot] = pad.sx;
                    dbg.lastStickY[slot] = pad.sy;
                    dbg.lastLTrig[slot] = pad.lTrig;
                    dbg.lastRTrig[slot] = pad.rTrig;
                    dbg.lastType[slot] = type;
#endif
                    slot++;
                    break;
                }
            }
        }
#if TM_TEST_TELEMETRY
        dbg.cardsDrawn = static_cast<u32>(slot);
        if (slot > 0)
        {
            dbg.totalFramesDrawn++;
        }
#endif
    }
}
}
